# Загружает ISO в QEMU и сохраняет кадры по сигналам из системы.
import os
import socket
import subprocess
import time

from PIL import Image

os.makedirs("out", exist_ok=True)
os.makedirs("docs/screenshots", exist_ok=True)
data = open("lichu.iso", "rb").read()
old = b"quiet loglevel=3"
assert data.count(old) == 1
open("out/shots.iso", "wb").write(data.replace(old, b"lichu.shots".ljust(16)))

# диск для хранилища и звуковая карта, чтобы окна «Хранилище» и «Звук» были не пустыми
subprocess.run(["truncate", "-s", "64M", "out/home.img"], check=True)
subprocess.run(["mke2fs", "-q", "-F", "-t", "ext4", "-L", "LICHUHOME", "out/home.img"], check=True)
extra = ["-drive", "file=out/home.img,format=raw,if=virtio", "-audiodev", "none,id=snd0",
         "-device", "intel-hda", "-device", "hda-duplex,audiodev=snd0"]

kvm = ["-enable-kvm", "-cpu", "host"] if os.access("/dev/kvm", os.W_OK) else []
qemu = subprocess.Popen(["qemu-system-x86_64", *kvm, "-m", "1024", "-smp", "2", "-display", "none",
                         "-cdrom", "out/shots.iso", *extra, "-serial", "file:out/shots.log",
                         "-monitor", "unix:out/monitor,server,nowait"])
time.sleep(2)
monitor = socket.socket(socket.AF_UNIX)
monitor.connect("out/monitor")


def command(text, pause=1.0):
    monitor.sendall((text + "\n").encode())
    time.sleep(pause)


done, deadline = set(), time.time() + 420
while time.time() < deadline and "end" not in done:
    time.sleep(0.5)
    try:
        lines = open("out/shots.log", errors="replace").read().split("\n")
    except OSError:
        continue
    for line in lines[:-1]:
        if not line.startswith("SHOT "):
            continue
        name = line[5:].strip()
        if name in done:
            continue
        done.add(name)
        if name == "end":
            break
        if name == "02-start-menu":
            command("sendkey meta_l", 2)
        if name == "11-lock":
            command("sendkey 1")
        if name == "09-snake":
            command("sendkey right", 0.8)
        command(f"screendump out/{name}.ppm", 1.5)
        if name == "02-start-menu":
            command("sendkey esc")
        if name == "00-login":
            command("sendkey ret", 2)
        Image.open(f"out/{name}.ppm").save(f"docs/screenshots/{name}.png", optimize=True)
        print("кадр", name)
qemu.kill()
assert "end" in done, "система не дошла до конца сценария"
