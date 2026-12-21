#!/bin/sh
# Проверка загрузки lichu.iso в QEMU с 1 ГБ памяти. Нужны qemu и 7z.
set -eu
7z e -y -oout lichu.iso boot/vmlinuz boot/initrd >/dev/null
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm -cpu host"
QEMU="qemu-system-x86_64 $KVM -m 1024 -smp 2 -display none -no-reboot"

# диск для хранилища /home: пустой ext4 с меткой, виден обоим запускам ниже
truncate -s 64M out/home.img
mke2fs -q -F -t ext4 -L LICHUHOME out/home.img
HOME_DISK="-drive file=out/home.img,format=raw,if=virtio -audiodev none,id=snd0 -device intel-hda -device hda-duplex,audiodev=snd0"

run() {   # $1 - имя, дальше параметры подключения носителя; WANT - ещё одна отметка
    name=$1; shift
    echo "=== $name"
    $QEMU "$@" -kernel out/vmlinuz -initrd out/initrd \
        -append "console=ttyS0 lichu.test" -serial file:out/$name.log &
    pid=$!
    for i in $(seq 1 240); do
        grep -q "TEST DONE" out/$name.log 2>/dev/null && break
        sleep 1
    done
    kill $pid; wait $pid 2>/dev/null || true
    tail -n 25 out/$name.log
    grep -E '^(Mem:|STAT|DOAS|TEST|NTPLOG|WIFI|SOUND)' out/$name.log || true
    for mark in "shell ok" "user ok" "doas ok" "tz ok" "wifi ok" "about ok" "mines ok" "fastfetch ok" "paint ok" "window ok" "overlay ok" "udev restart ok" "DONE"; do
        grep -q "TEST $mark" out/$name.log || { echo "ПРОВАЛ $name: нет '$mark'"; exit 1; }
    done
    [ -z "${WANT:-}" ] || grep -q "TEST $WANT" out/$name.log || { echo "ПРОВАЛ $name: нет '$WANT'"; exit 1; }
}
WANT="home new" run cd -cdrom lichu.iso $HOME_DISK
WANT="home ok" run usb -drive file=lichu.iso,format=raw,if=none,id=stick,readonly=on \
    -device qemu-xhci -device usb-storage,drive=stick $HOME_DISK

# обычная загрузка через GRUB, несколько раз подряд: ловим плавающие сбои.
# В копии образа к параметрам ядра добавлен отчёт в последовательный порт.
# строка заменяется на такую же по длине, поэтому структура образа не меняется
python3 - <<'PY'
data = open("lichu.iso", "rb").read()
old, new = b"quiet loglevel=3", b"lichu.test".ljust(16)
assert data.count(old) == 1, "не нашёл строку параметров ядра"
open("out/test.iso", "wb").write(data.replace(old, new))
PY
bad=0
for n in 1 2 3 4 5; do
    echo "=== grub $n"
    rm -f out/grub$n.log
    (for i in $(seq 1 90); do grep -q 'TEST DONE' out/grub$n.log 2>/dev/null && break; sleep 1; done
     sleep 3; echo "screendump out/screen$n.ppm"; sleep 3; echo quit) |
        $QEMU -cdrom out/test.iso -monitor stdio -serial file:out/grub$n.log >/dev/null
    grep -E 'XLOG.*(\(EE\)|using drv|no screens)|card|fb0|TEST DONE' out/grub$n.log | cut -c1-200 || true
    grep -q 'TEST DONE' out/grub$n.log || echo "нет отчёта из системы"
    grep -q 'TEST udev restart ok' out/grub$n.log || { echo "udevd не перезапустился"; bad=$((bad+1)); }
    grep 'udevd_crashed_at_boot' out/grub$n.log || true
    python3 - out/screen$n.ppm <<'PY' || bad=$((bad+1))
import sys
from collections import Counter
head, size, depth, data = open(sys.argv[1], "rb").read().split(b"\n", 3)
total = len(data) // 3
colors = Counter(data[i:i + 3] for i in range(0, total * 3, 3))
print("экран", size.decode(), [(c.hex(), 100 * n // total) for c, n in colors.most_common(3)])
# верхняя строка пикселей должна быть цветом панели, ниже разноцветные обои
width = int(size.split()[0])
row = data[5 * width * 3:6 * width * 3]
panel = sum(row[i:i + 3] == b"\x15\x10\x0d" for i in range(0, len(row), 3))
print(f"панель: {100 * panel // width}%, цветов на экране: {len(colors)}")
sys.exit(panel < width // 2 or len(colors) < 12)
PY
    # если стола нет, печатаем то, что написано на экране
    if ! grep -q 'TEST DONE' out/grub$n.log && command -v tesseract >/dev/null; then
        python3 -c 'import sys; from PIL import Image, ImageOps
im = Image.open(sys.argv[1]).convert("L"); ImageOps.invert(im).resize((im.width * 2, im.height * 2)).save("out/ocr.png")' out/screen$n.ppm
        tesseract out/ocr.png - --psm 6 2>/dev/null | grep . | tail -n 45 | sed 's/^/SCREEN /'
    fi
done
echo "=== неудачных загрузок: $bad из 5"
echo "всего запусков: 5"
[ $bad -eq 0 ]
