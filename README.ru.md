# Veyon для macOS (VeyonMacOS)

[![Build macOS DMG](https://github.com/krl76/VeyonMacOS/actions/workflows/macos.yml/badge.svg)](https://github.com/krl76/VeyonMacOS/actions/workflows/macos.yml)
[![Upstream Veyon](https://img.shields.io/badge/upstream-Veyon%204.11.6-blue)](https://github.com/veyon/veyon)
[![Platform](https://img.shields.io/badge/platform-macOS%20(Apple%20Silicon)-black?logo=apple)](https://github.com/krl76/VeyonMacOS/releases)
[![License: GPLv2+](https://img.shields.io/badge/license-GPLv2%2B-green.svg)](COPYING)

**Нативный порт [Veyon](https://veyon.io/) под macOS** для преподавательского компьютера. Позволяет запускать **Veyon Master**, **Veyon Configurator** и **Veyon CLI** на Mac и управлять учебными компьютерами на Windows (и Linux).

> **English documentation:** [README.md](README.md)

---

## Поддерживаемые функции

Текущая версия предназначена для сценария **«Учитель на macOS — ученики на Windows / Linux»** (совместима с официальным Veyon `4.11.x`).

| Функция | Статус | Примечание |
| --- | :---: | --- |
| **Veyon Master** (мониторинг экранов класса) | ✅ Работает | Нативный Qt 6 + `libjpeg-turbo` |
| **Veyon Configurator** (классы, ПК, ключи, настройки) | ✅ Работает | Конфиг в `~/Library/Application Support/Veyon/Veyon.conf` |
| **Встроенный поиск по локальной сети** (автопоиск ПК) | ✅ Работает | Находит ПК с Veyon в подсети, подтягивает имя и MAC-адрес |
| **Veyon CLI** (`veyon-cli`) | ✅ Работает | Внутри `Veyon Master.app/Contents/MacOS/veyon-cli` |
| **Аутентификация по ключам** (RSA 4096-bit) | ✅ Работает | Рекомендуемый способ для связки macOS ↔ Windows |
| **Просмотр и удалённое управление** | ✅ Работает | Полное управление мышью и клавиатурой на ПК учеников |
| **Блокировка / разблокировка экранов учеников** | ✅ Работает | Выполняется на стороне Windows-клиента |
| **Отправка текстовых сообщений** | ✅ Работает | Сообщения выбранным ученикам или всему классу |
| **Запуск программ и открытие сайтов** | ✅ Работает | Удалённый запуск приложений и URL на ПК учеников |
| **Передача и сбор файлов** | ✅ Работает | Раздача учебных материалов и сбор работ |
| **Скриншоты** | ✅ Работает | Сохраняются в `~/Library/Application Support/Veyon/Screenshots` |
| **Управление питанием** (Wake-on-LAN, перезагрузка, выключение, выход) | ✅ Работает | Нативное определение сетевого интерфейса macOS для WoL |
| **Демонстрация экрана ученика другим ученикам** | ✅ Работает | Через DemoServer на выбранном Windows-ПК |
| **Демонстрация экрана учителя с macOS** | 🚧 В планах | Потребует отдельный DemoServer на ScreenCaptureKit |
| **Клиентский сервис для macOS (`veyon-service`)** | 🚧 В планах | Следующий этап развития |

---

## Установка на macOS

### Вариант 1: Стандартный установщик (`.pkg` — рекомендуется)
1. Скачайте `Veyon-*-macos-arm64.pkg` со страницы [GitHub Releases](https://github.com/krl76/VeyonMacOS/releases).
2. Запустите `.pkg` *(если macOS предупредит о неизвестном разработчике — правый клик → **Открыть**)* и нажмите **Продолжить → Установить**.
3. Установщик сам скопирует **Veyon Master** и **Veyon Configurator** в **Программы (`/Applications`)**, создаст команду `veyon-cli` в `/usr/local/bin/veyon-cli` и снимет карантин.

### Вариант 2: Образ диска (`.dmg`)
1. Скачайте `Veyon-*-macos-arm64.dmg` со страницы [GitHub Releases](https://github.com/krl76/VeyonMacOS/releases).
2. Откройте `.dmg` и перетащите **Veyon Master** и **Veyon Configurator** в папку **Applications**.
3. При первом запуске (если macOS Gatekeeper предупредит о неподписанной сборке) выполните один раз в Терминале:
   ```bash
   xattr -cr "/Applications/Veyon Master.app" "/Applications/Veyon Configurator.app"
   ```

> При запросе macOS на доступ к **Локальной сети (Local Network)** нажмите **Разрешить (Allow)**.

---

## Пошаговая настройка: Учитель на macOS ↔ Ученики на Windows

### Шаг 1. Настройка компьютера преподавателя (macOS)
1. Откройте **Veyon Configurator.app**.
2. В разделе **Общие → Аутентификация** выберите **Аутентификация по файлам ключей (Key file authentication)**.
3. В разделе **Ключи аутентификации**:
   - Нажмите **Создать пару ключей** и введите имя (например, `teacher`).
   - Выберите **открытый (public)** ключ (`teacher/public`) и нажмите **Экспортировать ключ** — сохраните файл `teacher_public_key.pem` (на флешку или в общую папку).
4. В разделе **Места и компьютеры**:
   - Создайте место (например, `Кабинет 101`).
   - Нажмите **Найти в сети...**, чтобы автоматически найти все учебные ПК с запущенным Veyon в локальной подсети (имена и MAC-адреса подтянутся сами), либо добавьте их вручную кнопкой `+`.
5. Нажмите **Применить**.

### Шаг 2. Настройка компьютеров учеников (Windows)
1. Скачайте и установите официальный **Veyon 4.11.x для Windows** с [veyon.io/download](https://veyon.io/download/) (при установке снимите галочку *Veyon Master*, нужен только сервис).
2. Откройте **Veyon Configurator** на Windows:
   - В разделе **Общие → Аутентификация** выберите **Аутентификация по файлам ключей**.
   - В разделе **Ключи аутентификации** нажмите **Импортировать ключ** и выберите файл `teacher_public_key.pem`, скопированный с Mac.
   - Нажмите **Применить** (служба Veyon перезапустится).
3. Убедитесь, что компьютеры находятся в одной локальной сети и брандмауэр Windows разрешает подключения к Veyon Server (порт `11100` TCP — правило добавляется установщиком автоматически).

### Шаг 3. Запуск
Откройте **Veyon Master.app** на Mac, выберите свой кабинет в левой панели **Расположения и компьютеры** — экраны учебных компьютеров сразу появятся в сетке.

---

## Где хранятся настройки на macOS

- **Конфигурация:** `~/Library/Application Support/Veyon/Veyon.conf`
- **Ключи аутентификации:** `~/Library/Application Support/Veyon/keys/{private,public}/`
- **Скриншоты:** `~/Library/Application Support/Veyon/Screenshots/`
- **Консольная утилита:** `/Applications/Veyon Master.app/Contents/MacOS/veyon-cli`

---

## Сборка из исходников на macOS

### Требования
- macOS 13+ (проверено на macOS 15 Sequoia, Apple Silicon `arm64`)
- Xcode Command Line Tools (`xcode-select --install`)
- [Homebrew](https://brew.sh/)

### Установка зависимостей
```bash
brew install cmake ninja pkgconf qtbase qt5compat qttools qtsvg qthttpserver qca libpng jpeg-turbo lzo openldap cyrus-sasl
```

### Клонирование и сборка `.app` + `.dmg`
```bash
git clone --recursive https://github.com/krl76/VeyonMacOS.git
cd VeyonMacOS
./packaging/macos/build-macos.sh
```

Готовые приложения и установщик `.dmg` появятся в папке `dist/macos/`.

---

## Авторство и лицензия

Проект основан на открытом исходном коде **[Veyon](https://github.com/veyon/veyon)** (`v4.11.6`, © Tobias Junghans / Veyon Solutions) и распространяется под лицензией **GNU General Public License v2.0 or later (GPLv2+)** — см. файл [COPYING](COPYING).
