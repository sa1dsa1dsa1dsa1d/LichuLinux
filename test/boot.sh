#!/bin/sh
# Проверка загрузки lichu.iso в QEMU с 1 ГБ памяти. Нужны qemu и 7z.
set -eu
7z e -y -oout lichu.iso boot/vmlinuz boot/initrd >/dev/null
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm -cpu host"
QEMU="qemu-system-x86_64 $KVM -m 1024 -smp 2 -display none -no-reboot"

run() {   # $1 - имя, дальше параметры подключения носителя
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
    for mark in "icewm ok" "desktop ok" "overlay ok" "udev restart ok" "DONE"; do
        grep -q "TEST $mark" out/$name.log || { echo "ПРОВАЛ $name: нет '$mark'"; exit 1; }
    done
}
run cd -cdrom lichu.iso
run usb -drive file=lichu.iso,format=raw,if=none,id=stick,readonly=on \
    -device qemu-xhci -device usb-storage,drive=stick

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
for n in $(seq 1 30); do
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
sys.exit(colors[b"\xd9\x77\x2b"] <= total // 2)
PY
    # если стола нет, печатаем то, что написано на экране
    if ! grep -q 'TEST DONE' out/grub$n.log && command -v tesseract >/dev/null; then
        python3 -c 'import sys; from PIL import Image, ImageOps
im = Image.open(sys.argv[1]).convert("L"); ImageOps.invert(im).resize((im.width * 2, im.height * 2)).save("out/ocr.png")' out/screen$n.ppm
        tesseract out/ocr.png - --psm 6 2>/dev/null | grep . | tail -n 45 | sed 's/^/SCREEN /'
    fi
done
echo "=== неудачных загрузок: $bad из 30"
echo "всего запусков: 30"
[ $bad -eq 0 ]
