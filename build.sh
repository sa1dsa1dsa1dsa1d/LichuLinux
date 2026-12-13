#!/bin/sh
# Сборка lichu.iso. Запускается ВНУТРИ контейнера Alpine (см. README.md).
set -eu
ALPINE=v3.25
ROOT=/tmp/root ISO=/tmp/iso
MIRROR=https://dl-cdn.alpinelinux.org/alpine/$ALPINE
printf '%s\n' "$MIRROR/main" "$MIRROR/community" > /etc/apk/repositories
apk add --no-cache grub grub-bios grub-efi xorriso mtools

mkdir -p $ROOT/etc/apk/keys $ISO/boot/grub
cp /etc/apk/repositories $ROOT/etc/apk/
cp /etc/apk/keys/* $ROOT/etc/apk/keys/
# alpine-base не ставим намеренно: он тянет за собой OpenRC
apk add --root $ROOT --initdb --no-cache --repositories-file /etc/apk/repositories \
    alpine-baselayout alpine-keys alpine-release apk-tools busybox busybox-binsh musl-utils \
    linux-lts linux-firmware-none linux-firmware-amdgpu eudev bash \
    xorg-server xinit xrdb xsetroot setxkbmap xf86-input-libinput mesa-dri-gallium \
    icewm xterm font-misc-misc font-dejavu python3 python3-tkinter zathura zathura-pdf-mupdf

# из прошивок AMD оставляем только Stoney Ridge (ноутбуки HP 15-rb0xx),
# чтобы образ не разрастался; для другой видеокарты AMD уберите эту строку
find $ROOT -path '*firmware/amdgpu/*' ! -name 'stoney*' ! -type d -delete
echo "Прошивки AMD: $(find $ROOT -path '*firmware/amdgpu/stoney*' | wc -l)"
cp $ROOT/boot/vmlinuz-lts $ISO/boot/vmlinuz
rm -rf $ROOT/boot/*
cp /etc/apk/repositories /tmp/repos
cp -r /src/files/. $ROOT/
cp /tmp/repos $ROOT/etc/apk/repositories
wget -O $ROOT/usr/share/lichu/neofetch \
    https://raw.githubusercontent.com/dylanaraps/neofetch/7.1.0/neofetch
chmod +x $ROOT/init $ROOT/etc/lichu/rc $ROOT/etc/lichu/down $ROOT/etc/lichu/session \
    $ROOT/etc/lichu/xinitrc $ROOT/usr/local/bin/* $ROOT/usr/share/lichu/neofetch

# вся система целиком уезжает в initramfs и работает из памяти
(cd $ROOT && find . | cpio -o -H newc | gzip -6) > $ISO/boot/initrd.gz
cat > $ISO/boot/grub/grub.cfg <<'CFG'
set timeout=2
menuentry "Lichu Linux" {
    linux /boot/vmlinuz quiet loglevel=3
    initrd /boot/initrd.gz
}
CFG
grub-mkrescue -o /src/lichu.iso $ISO
echo "Готово: lichu.iso"
