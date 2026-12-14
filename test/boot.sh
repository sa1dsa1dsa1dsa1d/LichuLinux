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

# обычная загрузка через GRUB: на экране должен появиться оранжевый стол
echo "=== grub"
(sleep 100; echo "screendump out/screen.ppm"; sleep 3; echo quit) |
    $QEMU -cdrom lichu.iso -monitor stdio >/dev/null
python3 - <<'PY'
from collections import Counter
head, size, depth, data = open("out/screen.ppm", "rb").read().split(b"\n", 3)
total = len(data) // 3
colors = Counter(data[i:i + 3] for i in range(0, total * 3, 3))
print("экран", size.decode(), [(c.hex(), 100 * n // total) for c, n in colors.most_common(4)])
orange = colors[b"\xd9\x77\x2b"]
print(f"оранжевых точек: {100 * orange // total}%")
assert orange > total // 2, "рабочий стол не появился"
PY
