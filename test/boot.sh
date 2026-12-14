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
    for mark in "icewm ok" "desktop ok" "overlay ok" "DONE"; do
        grep -q "TEST $mark" out/$name.log || { echo "ПРОВАЛ $name: нет '$mark'"; exit 1; }
    done
}
run cd -cdrom lichu.iso
run usb -drive file=lichu.iso,format=raw,if=none,id=stick,readonly=on \
    -device qemu-xhci -device usb-storage,drive=stick

# обычная загрузка через GRUB, несколько раз подряд: ловим плавающие сбои.
# В копии образа к параметрам ядра добавлен отчёт в последовательный порт.
7z e -y -oout lichu.iso boot/grub/grub.cfg >/dev/null
chmod u+w out/grub.cfg
sed -i 's/quiet loglevel=3/quiet loglevel=3 console=ttyS0 console=tty0 lichu.test/' out/grub.cfg
rm -f out/test.iso
# xorriso возвращает ненулевой код и на предупреждениях, поэтому проверяем результат сами
xorriso -indev lichu.iso -outdev out/test.iso -boot_image any replay -overwrite on \
    -map out/grub.cfg /boot/grub/grub.cfg >out/xorriso.log 2>&1 || true
7z e -so out/test.iso boot/grub/grub.cfg | grep -q lichu.test ||
    { tail -n 15 out/xorriso.log; echo "не удалось подготовить тестовый образ"; exit 1; }
bad=0
for n in 1 2 3 4 5; do
    echo "=== grub $n"
    (sleep 70; echo "screendump out/screen$n.ppm"; sleep 3; echo quit) |
        $QEMU -cdrom out/test.iso -monitor stdio -serial file:out/grub$n.log >/dev/null
    grep -E 'XLOG.*(\(EE\)|using drv|no screens)|card|fb0|TEST DONE' out/grub$n.log | cut -c1-200 || true
    grep -q 'TEST DONE' out/grub$n.log || echo "нет отчёта из системы"
    python3 - out/screen$n.ppm <<'PY' || bad=$((bad+1))
import sys
from collections import Counter
head, size, depth, data = open(sys.argv[1], "rb").read().split(b"\n", 3)
total = len(data) // 3
colors = Counter(data[i:i + 3] for i in range(0, total * 3, 3))
print("экран", size.decode(), [(c.hex(), 100 * n // total) for c, n in colors.most_common(3)])
sys.exit(colors[b"\xd9\x77\x2b"] <= total // 2)
PY
done
echo "=== неудачных загрузок: $bad из 5"
[ $bad -eq 0 ]
