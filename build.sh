#!/bin/sh
# Сборка lichu.iso. Запускается ВНУТРИ контейнера Alpine (см. README.md).
set -eu
ALPINE=v3.25
ROOT=/tmp/root ISO=/tmp/iso
MIRROR=https://dl-cdn.alpinelinux.org/alpine/$ALPINE
printf '%s\n' "$MIRROR/main" "$MIRROR/community" > /etc/apk/repositories
apk add --no-cache grub grub-bios grub-efi xorriso mtools squashfs-tools

mkdir -p $ROOT/etc/apk/keys $ISO/boot/grub $ISO/lichu
cp /etc/apk/repositories $ROOT/etc/apk/
cp /etc/apk/keys/* $ROOT/etc/apk/keys/
# alpine-base не ставим намеренно: он тянет за собой OpenRC
apk add --root $ROOT --initdb --no-cache --repositories-file /etc/apk/repositories \
    alpine-baselayout alpine-keys alpine-release apk-tools busybox busybox-binsh musl-utils \
    linux-lts mkinitfs linux-firmware-none linux-firmware-amdgpu eudev bash \
    xorg-server xinit xrdb setxkbmap libx11 libxft xf86-input-libinput \
    xterm font-misc-misc font-dejavu python3 python3-tkinter ca-certificates-bundle doas e2fsprogs tzdata wpa_supplicant iw wireless-regdb alsa-utils

# прошивки Wi-Fi: Realtek (RTL8723BE и родственные в ноутбуках HP). Если пакета в выпуске
# нет, сборка не падает, но строка ниже покажет, что Wi-Fi останется без прошивки
for fw in linux-firmware-rtlwifi linux-firmware-rtw88; do
    apk add --root $ROOT --no-cache --repositories-file /etc/apk/repositories $fw \
        || echo "НЕТ ПАКЕТА $fw"
done
echo "Прошивки Wi-Fi: $(find $ROOT/lib/firmware -path '*rtlwifi*' -o -path '*rtw88*' | wc -l)"

# из прошивок AMD оставляем только Stoney Ridge (ноутбуки HP 15-rb0xx),
# чтобы образ не разрастался; для другой видеокарты AMD уберите эту строку
find $ROOT -path '*firmware/amdgpu/*' ! -name 'stoney*' ! -type d -delete
echo "Прошивки AMD: $(find $ROOT -path '*firmware/amdgpu/stoney*' | wc -l)"
# своя оболочка собирается здесь же, в образ попадает только готовая программа
apk add --no-cache gcc musl-dev libx11-dev libxft-dev pkgconf
gcc -Os -s -Wall -Wextra -o /tmp/lichu-shell /src/shell/lichu-shell.c $(pkg-config --cflags --libs x11 xft)

cp $ROOT/boot/vmlinuz-lts $ISO/boot/vmlinuz
rm -rf $ROOT/boot/*
cp /etc/apk/repositories /tmp/repos
cp -r /src/files/. $ROOT/
mkdir -p $ROOT/usr/local/bin
cp /tmp/lichu-shell $ROOT/usr/local/bin/lichu-shell
cp /tmp/repos $ROOT/etc/apk/repositories
wget -O $ROOT/usr/share/lichu/neofetch \
    https://raw.githubusercontent.com/dylanaraps/neofetch/7.1.0/neofetch
# обычный пользователь lichu (пароль lichu: нужен для doas и входа на tty2); root заперт
chroot $ROOT adduser -D -h /home/lichu -s /bin/sh lichu
for g in wheel video audio input; do chroot $ROOT addgroup lichu $g 2>/dev/null || true; done
echo 'lichu:lichu' | chroot $ROOT chpasswd
chroot $ROOT passwd -l root || true
chmod 4755 $ROOT/usr/bin/doas
chmod 644 $ROOT/etc/doas.conf $ROOT/etc/doas.d/lichu.conf
chmod +x $ROOT/etc/lichu/shots $ROOT/etc/lichu/selftest $ROOT/etc/lichu/rc $ROOT/etc/lichu/down $ROOT/etc/lichu/session \
    $ROOT/etc/lichu/xinitrc $ROOT/usr/local/bin/* $ROOT/usr/share/lichu/neofetch

# выбрасываем модули для того, чего в Lichu нет: Bluetooth, редкие Wi-Fi и звуковые карты (оставлены HDA и USB), ТВ-тюнеры,
# серверное железо, редкие сети и файловые системы. Зависимости остальных сохраняются.
KVER=$(ls $ROOT/lib/modules)
DROP='^kernel/(sound/(soc|firewire|isa|pcmcia|drivers|parisc|sh|xen|x86)/|sound/pci/([^h]|hdsp)|net/(bluetooth|sctp|tipc|dccp|rds|can|ax25|netrom|rose|appletalk|atm|x25|ceph|sunrpc|9p|batman-adv|openvswitch|l2tp|nfc|6lowpan|ieee802154)/'
DROP="$DROP"'|drivers/(staging|infiniband|isdn|bluetooth|iio|comedi|atm|fpga|firewire|media/(usb|pci|platform|tuners|dvb-frontends|radio|i2c)|net/(can|wan|hamradio|arcnet|fddi|ieee802154|wwan))/'
DROP="$DROP"'|drivers/net/wireless/(admtek|atmel|cisco|intersil|marvell|microchip|purelifi|quantenna|rsi|silabs|st|ti|zydas|legacy)/'
DROP="$DROP"'|drivers/net/ethernet/(mellanox|chelsio|qlogic|netronome|cavium|hisilicon|huawei|pensando|sfc|fungible|google|amazon|microsoft)/'
DROP="$DROP"'|drivers/scsi/(lpfc|qla2xxx|qla4xxx|bfa|csiostor|qedf|qedi|be2iscsi|bnx2fc)/'
DROP="$DROP"'|fs/(nfs|nfsd|smb|ceph|gfs2|ocfs2|xfs|btrfs|jfs|afs|coda|orangefs|f2fs|ubifs|jffs2)/)'
awk -v drop="$DROP" '{m=$1; sub(/:$/,"",m); all[m]=1
     if (m !~ drop) { keep[m]=1; for (i=2;i<=NF;i++) keep[$i]=1 } }
     END { for (m in all) if (!(m in keep)) print m }' $ROOT/lib/modules/$KVER/modules.dep > /tmp/drop
echo "SIZE dropped_modules=$(wc -l < /tmp/drop)"
while read -r m; do rm "$ROOT/lib/modules/$KVER/$m"; done < /tmp/drop
chroot $ROOT depmod $KVER

# часовые пояса: нужны только сами зоны (без дублей posix/right), по умолчанию Москва
rm -rf $ROOT/usr/share/zoneinfo/posix $ROOT/usr/share/zoneinfo/right
ln -sf /usr/share/zoneinfo/Europe/Moscow $ROOT/etc/localtime
chroot $ROOT busybox --list | grep -qx ntpd || { echo "в busybox нет ntpd"; exit 1; }

# документация, переводы и части Python, которые никто не запускает
rm -rf $ROOT/usr/share/man $ROOT/usr/share/doc $ROOT/usr/share/gtk-doc $ROOT/usr/share/locale \
    $ROOT/var/cache/apk/* $ROOT/usr/lib/python3*/idlelib $ROOT/usr/lib/python3*/ensurepip \
    $ROOT/usr/lib/python3*/turtledemo $ROOT/usr/lib/python3*/pydoc_data

# маленький initramfs: только драйверы дисков и наш скрипт initramfs-init
printf '%s\n' kernel/fs/overlayfs kernel/fs/squashfs kernel/fs/isofs kernel/fs/fat \
    kernel/fs/nls 'kernel/drivers/block/loop.ko*' > $ROOT/etc/mkinitfs/features.d/lichu.modules
[ -e $ROOT/dev/null ] || mknod -m 666 $ROOT/dev/null c 1 3
cp /src/initramfs-init $ROOT/tmp/lichu-init
chmod +x $ROOT/tmp/lichu-init
chroot $ROOT mkinitfs -F "base ata scsi cdrom usb virtio mmc nvme lichu" \
    -i /tmp/lichu-init -o /tmp/initrd $KVER
mv $ROOT/tmp/initrd $ISO/boot/initrd
rm $ROOT/tmp/lichu-init

# сама система: сжатый образ, который читается с диска по мере надобности
mksquashfs $ROOT $ISO/lichu/system.squashfs -comp zstd -noappend -no-progress
ls -l $ISO/boot $ISO/lichu
echo "SIZE modules_mib=$(du -sm $ROOT/lib/modules/ | cut -f1) total_mib=$(du -sm $ROOT | cut -f1)"
du -am $ROOT/usr/lib $ROOT/usr/share | sort -rn | head -25 | sed 's/^/BIG /'
cat > $ISO/boot/grub/grub.cfg <<'CFG'
set timeout=2
menuentry "Lichu Linux" {
    linux /boot/vmlinuz quiet loglevel=3
    initrd /boot/initrd
}
CFG
grub-mkrescue -o /src/lichu.iso $ISO -volid LICHU
echo "Готово: lichu.iso"
