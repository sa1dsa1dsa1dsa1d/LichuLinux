# Lichu Linux

Лёгкий live-дистрибутив на основе Alpine Linux с тёплым оранжевым
рабочим столом в духе конца 90-х.

> Ранняя версия. Живая система: читается с CD или флешки и ничего не ставит на диск.

> [!NOTE]
> Версия 0.1 запускалась на реальном ноутбуке HP 15-rb0xx. Текущая версия
> проверена в эмуляторе QEMU с 1 ГБ памяти, на настоящем железе ещё нет.
> Если что-то сломалось, создайте Issue и приложите снимок экрана.

## Скриншоты

Сняты автоматически с загруженного ISO в эмуляторе QEMU (1 ГБ памяти).

<table>
<tr>
<td width="50%" align="center"><img src="docs/screenshots/01-desktop.png" alt="Рабочий стол"><br>Рабочий стол</td>
<td width="50%" align="center"><img src="docs/screenshots/02-start-menu.png" alt="Меню «Пуск»"><br>Меню «Пуск»</td>
</tr>
<tr>
<td width="50%" align="center"><img src="docs/screenshots/03-files.png" alt="Новый файловый менеджер"><br>Новый файловый менеджер</td>
<td width="50%" align="center"><img src="docs/screenshots/04-browser.png" alt="Браузер «Светлячок»"><br>Браузер «Светлячок»</td>
</tr>
<tr>
<td width="50%" align="center"><img src="docs/screenshots/05-terminal.png" alt="Терминал и neofetch"><br>Терминал и neofetch</td>
<td width="50%" align="center"><img src="docs/screenshots/06-notepad.png" alt="Блокнот"><br>Блокнот</td>
</tr>
<tr>
<td width="50%" align="center"><img src="docs/screenshots/07-calculator.png" alt="Калькулятор"><br>Калькулятор</td>
<td width="50%" align="center"><img src="docs/screenshots/08-reader.png" alt="Читалка"><br>Читалка</td>
</tr>
<tr>
<td width="50%" align="center"><img src="docs/screenshots/09-snake.png" alt="Змейка"><br>Змейка</td>
<td width="50%" align="center"><img src="docs/screenshots/10-trash.png" alt="Корзина"><br>Корзина</td>
</tr>
<tr>
<td width="50%" align="center"><img src="docs/screenshots/00-login.png" alt="Вход"><br>Экран входа</td>
<td width="50%" align="center"><img src="docs/screenshots/11-lock.png" alt="Блокировка"><br>Блокировка пин-кодом</td>
</tr>
</table>

## Сравнение: IceWM и своя оболочка

Ветка `main` использует IceWM, ветка `Unstable` — свою оболочку на C.

<p align="center"><img src="docs/comparison.png" width="720" alt="Диаграмма: память, размер системы и число пакетов в main и Unstable"></p>

| Замер | `main` | `Unstable` | Разница |
|---|---|---|---|
| `free`: занято, МиБ | 163 | 155 | −8 |
| neofetch: память, МиБ | 173 | 167 | −6 |
| Пакеты до чистки, МиБ | 543 | 503 | −40 |
| Образ squashfs, МиБ | 189 | 174 | −15 |
| Архив с ISO, МиБ | 223 | 208 | −15 |
| Пакетов, штук | 173 | 124 | −49 |

Память измерена в QEMU (всего доступно 966 МиБ) при открытом терминале,
по одному замеру на версию: разница в несколько мегабайт может быть погрешностью.

## Возможности

- Простая загрузка: busybox init и один скрипт вместо OpenRC и systemd
- Своя оболочка на C: окна, верхняя панель с кнопкой «Пуск», часы и обои
- Блокнот, калькулятор, файлы, корзина, читалка и терминал
- Браузер «Светлячок»: текст и ссылки, без JavaScript и картинок
- Змейка
- neofetch с логотипом-личи

## Roadmap

### 0.1 (готово)

- [x] Живая система на Alpine с busybox init
- [x] Оранжевый рабочий стол и базовые программы
- [x] Сборка ISO через GitHub Actions
- [x] Запуск на реальном ноутбуке (HP 15-rb0xx)

### 0.2: меньше памяти

- [x] Читать систему из squashfs, а не распаковывать целиком в RAM
- [x] Убрать лишние модули ядра и пакеты
- [x] Запуск на виртуальной машине с 1 ГБ памяти
- [ ] Запуск на компьютере с 1 ГБ памяти

### 0.3: удобство

- [x] Удобный файловый менеджер
- [x] Свой лёгкий браузер «Светлячок»
- [ ] Своя оболочка и рабочий стол вместо IceWM (ветка `Unstable`)
- [x] Обои на выбор: правый щелчок по столу (закат, ночь, рассвет)
- [ ] Проверка в libvirt (QEMU + KVM + virt-manager)
- [ ] Настройка сети и Wi-Fi
- [ ] Сохранение файлов после перезагрузки

### 1.0

- [ ] Установка на диск

## Ветки

- `main`: проверенная версия
- `Unstable`: разработка, здесь всё может ломаться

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

- Рабочий стол работает под обычным пользователем `lichu`, права администратора через `doas` (`sudo` — то же самое). Пароль по умолчанию `lichu`, поменяйте командой `passwd`
- Файлы пропадают после выключения
- Носитель с системой нельзя вынимать во время работы
- Нет Wi-Fi, звука и Bluetooth

## Благодарности

[Alpine Linux](https://alpinelinux.org), [neofetch](https://github.com/dylanaraps/neofetch) (Dylan Araps, MIT).

## Участие ИИ

Проект создан при участии ИИ-ассистента **Claude Sonnet 5.5** (Anthropic).
