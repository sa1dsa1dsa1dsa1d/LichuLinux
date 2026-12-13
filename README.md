# Lichu Linux

Лёгкий live-дистрибутив на основе Alpine Linux с тёплым оранжевым
рабочим столом в духе конца 90-х.

> Ранняя версия 0.1. Система работает из памяти и ничего не ставит на диск.

## Возможности

- Простая загрузка: busybox init и один скрипт вместо OpenRC и systemd
- Оконный менеджер IceWM со своей чёрно-оранжевой темой и кнопкой «Пуск»
- Блокнот, калькулятор, файлы, корзина, читалка, просмотр PDF и терминал
- Змейка
- neofetch с логотипом-личи

## Сборка

Через GitHub: вкладка **Actions** → **Build ISO** → артефакт `lichu-iso`.

Локально (нужен Docker):

```sh
docker run --rm --platform linux/amd64 -v "${PWD}:/src" alpine:3.25 sh /src/build.sh
```

## Запуск

```sh
qemu-system-x86_64 -m 2G -cdrom lichu.iso
```

В VirtualBox: Linux 64-bit, 2048 МБ памяти, графика VMSVGA.

Переключение раскладки: **Alt+Shift**.

## Ограничения

- Сеанс работает под root
- Файлы пропадают после выключения

## Благодарности

[Alpine Linux](https://alpinelinux.org), [IceWM](https://ice-wm.org),
[neofetch](https://github.com/dylanaraps/neofetch) (Dylan Araps, MIT).

