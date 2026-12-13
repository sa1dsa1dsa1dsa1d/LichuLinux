# Lichu Linux 0.1

Живая система на основе Alpine Linux: работает целиком из памяти, на диск ничего не ставит.
Вместо OpenRC и systemd здесь busybox init и один скрипт `files/etc/lichu/rc`.

## Сборка ISO (нужны Docker и интернет)

Откройте терминал в этой папке и выполните (Linux, macOS, PowerShell):

    docker run --rm --platform linux/amd64 -v "${PWD}:/src" alpine:3.25 sh /src/build.sh

Появится файл `lichu.iso`.

## Запуск

VirtualBox: новая машина, Linux (64-bit), 2048 МБ памяти, графика VMSVGA, подключить lichu.iso.
QEMU:

    qemu-system-x86_64 -m 2G -cdrom lichu.iso

Раскладка: Alt+Shift. Консоль без графики: Ctrl+Alt+F2.

Система работает под root, после выключения файлы пропадают.
neofetch: (c) Dylan Araps, лицензия MIT, скачивается при сборке.
