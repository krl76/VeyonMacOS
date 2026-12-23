<div align="center">

<img src="packaging/macos/assets/VeyonMaster.png" width="112" height="112" alt="Иконка VeyonMacOS" />

# Veyon для macOS (VeyonMacOS)

**Бесплатная программа с открытым исходным кодом для управления компьютерным классом с macOS**
*Порт [Veyon](https://veyon.io/) от сообщества — управляйте учебными ПК на Windows и Linux нативно с Mac.*

[![Build macOS Installers](https://github.com/krl76/VeyonMacOS/actions/workflows/macos.yml/badge.svg)](https://github.com/krl76/VeyonMacOS/actions/workflows/macos.yml)
[![Latest Release](https://img.shields.io/github/v/release/krl76/VeyonMacOS?label=скачать&color=0ea5e9)](https://github.com/krl76/VeyonMacOS/releases)
[![Downloads](https://img.shields.io/github/downloads/krl76/VeyonMacOS/total?label=скачиваний&color=16a34a)](https://github.com/krl76/VeyonMacOS/releases)
[![Upstream Veyon](https://img.shields.io/badge/upstream-Veyon%204.11.7-blue)](https://github.com/veyon/veyon)
[![Platform](https://img.shields.io/badge/platform-macOS%2013%2B%20(Apple%20Silicon)-black?logo=apple)](https://github.com/krl76/VeyonMacOS/releases)
[![License: GPLv2+](https://img.shields.io/badge/license-GPLv2%2B-green.svg)](COPYING)

[Скачать (.pkg / .dmg)](https://github.com/krl76/VeyonMacOS/releases) • [Скриншоты](#скриншоты) • [Быстрая настройка](#пошаговая-настройка-учитель-на-macos--ученики-на-windows) • [FAQ](#частые-вопросы-faq) • [Поддержать проект](#поддержать-проект) • **[English README](README.md)**

</div>

---

## О проекте

**VeyonMacOS** — это бесплатный неофициальный порт **[Veyon](https://veyon.io/) (Virtual Eye On Networks)** под **macOS (Apple Silicon M1/M2/M3/M4)**, созданный сообществом. Он позволяет преподавателям, учителям информатики и администраторам запускать **Veyon Master**, **Veyon Configurator** и **Veyon CLI** нативно на Mac для мониторинга и управления учебными компьютерами на **Windows и Linux**.

Если вы ищете **бесплатную open-source альтернативу для macOS** таким программам, как **NetSupport School**, **LanSchool**, **AB Tutor**, **Mythware**, **iTALC** или **Apple Classroom** (который не умеет управлять компьютерами на Windows и Linux) — **VeyonMacOS** решает эту задачу из коробки. На компьютеры учеников ставится обычный официальный **Veyon (`4.11.x`)** — без подписок, облаков и виртуальных машин.

### Главные особенности macOS-порта
- **Нативная демонстрация экрана с macOS (`ScreenCaptureKit`)** — транслируйте ученикам **весь экран**, **одно конкретное окно** (удобно для **режима докладчика** в Keynote / PowerPoint / Google Slides — ученики видят только чистые слайды во весь экран, а заметки докладчика остаются на вашем Mac!) или **приложение целиком**, с адаптацией под **16:9 без чёрных полос**, выбором разрешения (`720p` / `1080p` / `2K` / `Retina`) и скрытием окна `Veyon Master`.
- **Современный интерфейс в стиле macOS** — собственные тёмная и светлая темы, автоматически подстраивающиеся под систему, нативные иконки Apple HIG и чёткий Retina splash-экран.
- **Встроенный автопоиск компьютеров в локальной сети** — в один клик находит все ПК с запущенным Veyon в подсети и сам заполняет имена хостов и MAC-адреса.
- **Быстрый Retina HiDPI-просмотр и закреплённая панель управления** — плавная отрисовка и удобная верхняя панель в окне удалённого доступа («Скрывать / Закрепить» или `Cmd+Shift+T`).
- **Удобная установка и быстрый старт** — классический мастер установки `.pkg` и оформленный образ `.dmg`, полностью автономные `.app` (без установки Homebrew) и встроенная инструкция при первом запуске Configurator.
- **100% совместимость с официальным Veyon `4.11.x`** на Windows и Linux.

---

## Скриншоты

<p align="center">
  <img src="docs/screenshots/master.png" width="880" alt="Veyon Master на macOS" />
  <br />
  <em>Veyon Master на macOS — сетка мониторинга класса и панель инструментов преподавателя</em>
</p>

<p align="center">
  <img src="docs/screenshots/configurator.png" width="49%" alt="Veyon Configurator на macOS" />
  <img src="docs/screenshots/dmg.png" width="49%" alt="Оформленный DMG-установщик VeyonMacOS" />
  <br />
  <em>Veyon Configurator (современная тёмная тема macOS) и оформленный DMG-установщик</em>
</p>

---

## Поддерживаемые функции

Текущая версия предназначена для сценария **«Учитель на macOS — ученики на Windows / Linux»** (совместима с официальным Veyon `4.11.x`).

| Функция | Статус | Примечание |
| --- | :---: | --- |
| **Veyon Master** (мониторинг экранов класса) | ✅ Работает | Нативный Qt 6 + `libjpeg-turbo`, Retina HiDPI |
| **Veyon Configurator** (классы, ПК, ключи, настройки) | ✅ Работает | Конфиг в `~/Library/Application Support/Veyon/Veyon.conf` |
| **Встроенный поиск по локальной сети** (автопоиск ПК) | ✅ Работает | Находит ПК с Veyon (порт `11100`), подтягивает имя и MAC |
| **Veyon CLI** (`veyon-cli`) | ✅ Работает | Устанавливается в `/usr/local/bin/veyon-cli` через `.pkg` |
| **Аутентификация по ключам** (RSA 4096-bit) | ✅ Работает | Рекомендуемый способ для связки macOS ↔ Windows/Linux |
| **Просмотр и удалённое управление** | ✅ Работает | Полное управление мышью и клавиатурой + закреплённая панель |
| **Блокировка / разблокировка экранов учеников** | ✅ Работает | Выполняется на стороне Windows/Linux-клиента |
| **Отправка текстовых сообщений** | ✅ Работает | Сообщения выбранным ученикам или всему классу |
| **Запуск программ и открытие сайтов** | ✅ Работает | Удалённый запуск приложений и URL на ПК учеников |
| **Передача и сбор файлов** | ✅ Работает | Раздача учебных материалов и сбор работ |
| **Скриншоты** | ✅ Работает | Сохраняются в `~/Library/Application Support/Veyon/Screenshots` |
| **Управление питанием** (Wake-on-LAN, перезагрузка, выключение, выход) | ✅ Работает | Нативное определение сетевого интерфейса macOS для WoL |
| **Демонстрация экрана ученика другим ученикам** | ✅ Работает | Через DemoServer на ПК ученика + окно предпросмотра на Mac |
| **Демонстрация экрана учителя с macOS** | ✅ Работает | Нативный `ScreenCaptureKit` DemoServer (экран, окно или приложение + пресеты качества) |
| **Клиентский сервис для macOS (`veyon-service`)** | 🚧 В планах | Следующий этап по запросам сообщества |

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

> **Разрешения macOS:**
> - При запросе на доступ к **Локальной сети (Local Network)** нажмите **Разрешить (Allow)**, иначе macOS заблокирует подключение к ПК в классе.
> - Для демонстрации экрана/окна/презентации с Mac ученикам выдайте **Veyon Master** доступ в *Системные настройки → Конфиденциальность и безопасность → Запись экрана и системного звука*.

---

## Пошаговая настройка: Учитель на macOS ↔ Ученики на Windows

### Шаг 1. Настройка компьютера преподавателя (macOS)
1. Откройте **Veyon Configurator**.
2. В разделе **Общие → Аутентификация** выберите **Аутентификация по файлам ключей (Key file authentication)**.
3. В разделе **Ключи аутентификации**:
   - Нажмите **Создать пару ключей** и введите имя (например, `teacher`).
   - Выберите **открытый (public)** ключ (`teacher/public`) и нажмите **Экспортировать ключ** — сохраните файл `teacher_public_key.pem` (на флешку или в общую папку).
4. В разделе **Места и компьютеры**:
   - Создайте место (например, `Кабинет 101`).
   - Нажмите **Найти в сети...**, чтобы автоматически найти все учебные ПК с запущенным Veyon в локальной подсети (имена и MAC-адреса подтянутся сами), либо добавьте их вручную кнопкой `+`.
5. Нажмите **Применить**.

### Шаг 2. Настройка компьютеров учеников (Windows / Linux)
1. Скачайте и установите официальный **Veyon 4.11.x** с [veyon.io/download](https://veyon.io/download/) *(при установке на ПК учеников снимите галочку Veyon Master — нужен только сервис)*.
2. Откройте **Veyon Configurator** на ПК ученика:
   - В разделе **Общие → Аутентификация** выберите **Аутентификация по файлам ключей**.
   - В разделе **Ключи аутентификации** нажмите **Импортировать ключ** и выберите файл `teacher_public_key.pem`, скопированный с Mac.
   - Нажмите **Применить** (служба Veyon перезапустится).
3. Убедитесь, что компьютеры находятся в одной локальной сети и брандмауэр разрешает подключения к порту `11100` TCP *(добавляется официальным установщиком Windows автоматически)*.

### Шаг 3. Запуск
Откройте **Veyon Master** на Mac, выберите свой кабинет в левой панели **Расположения и компьютеры** — экраны учебных компьютеров сразу появятся в сетке!

---

## Частые вопросы (FAQ)

<details>
<summary><strong>Есть ли официальный Veyon для macOS?</strong></summary>

Официальный проект Veyon выпускает сборки только под Windows и Linux. **VeyonMacOS** — это открытый порт сообщества (GPLv2+), собранный нативно под macOS с собственным платформенным плагином и улучшенным macOS-интерфейсом.
</details>

<details>
<summary><strong>Можно ли бесплатно управлять компьютерным классом на Windows с MacBook?</strong></summary>

Да! На Mac преподавателя ставится **VeyonMacOS**, а на компьютеры учеников — обычный бесплатный **Veyon** с официального сайта. Всё работает напрямую по локальной сети или Wi-Fi без платных лицензий.
</details>

<details>
<summary><strong>Будет ли проект развиваться дальше?</strong></summary>

Да! Работа над портом будет **продолжаться по мере необходимости и запросов сообщества**. Если вам нужны новые возможности — например, **демонстрация экрана учителя с macOS** (Demo Server на `ScreenCaptureKit`), сборки под **Intel Mac (`x86_64`)**, **клиентский сервис для macOS** или **нотаризация Apple** — ставьте звёздочку репозиторию и оставляйте заявку через [Feature Request](https://github.com/krl76/VeyonMacOS/issues/new/choose).
</details>

---

## Планы развития (Roadmap)

Приоритеты определяются реальными запросами преподавателей и сообщества:
- [x] **macOS Demo Server** (`ScreenCaptureKit` + встроенный `libvncserver`) — трансляция экрана, окна или приложения учителя с Mac на ПК учеников
- [ ] Сборки под **Intel (`x86_64`) / Universal2**
- [ ] **Клиентский сервис для macOS (`veyon-service`)** для классов с Mac
- [ ] **Подпись и нотаризация Apple Developer** (запуск без предупреждений Gatekeeper)
- [ ] Синхронизация с новыми релизами оригинального **Veyon**

---

## Поддержать проект

**VeyonMacOS** полностью бесплатен и распространяется с открытым исходным кодом (GPLv2+). Если порт помогает вам в работе и вы хотите поддержать дальнейшее развитие (например, разработку macOS Demo Server, сборки под Intel и оплату аккаунта Apple Developer для нотаризации), вы можете поддержать проект добровольным крипто-донатом:

| Сеть / Криптовалюта | Адрес кошелька |
| --- | --- |
| **USDT (TRC-20) / TRX** | `TAptNkqTNKFEdSrQs1h95PRCKcUWHnxuy2` |
| **TON / USDT (TON)** | `UQB0h_Gs3HIf4EeXoZ-GnGuSddBvXbDjEMRC2-UjHy3uSwde` |

Любая звёздочка ⭐, баг-репорт, PR или донат мотивируют развивать macOS-порт дальше!

---

## Где хранятся настройки на macOS

- **Конфигурация:** `~/Library/Application Support/Veyon/Veyon.conf`
- **Ключи аутентификации:** `~/Library/Application Support/Veyon/keys/{private,public}/`
- **Скриншоты:** `~/Library/Application Support/Veyon/Screenshots/`
- **Консольная утилита:** `/usr/local/bin/veyon-cli` *(или `/Applications/Veyon Master.app/Contents/MacOS/veyon-cli`)*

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

### Клонирование и сборка `.app`, `.pkg` и `.dmg`
```bash
git clone --recursive https://github.com/krl76/VeyonMacOS.git
cd VeyonMacOS
./packaging/macos/build-macos.sh
```

Готовые приложения, `.pkg` и `.dmg` появятся в папке `dist/macos/`.

---

## Сообщить об ошибке и участие в проекте

Баг-репорты, предложения и Pull Request принимаются на **русском и английском языках** — см. [CONTRIBUTING.md](CONTRIBUTING.md) и [шаблоны Issues](https://github.com/krl76/VeyonMacOS/issues/new/choose).

## Авторство и лицензия

Проект является неофициальным **портом сообщества под macOS**, основанным на открытом исходном коде **[Veyon](https://github.com/veyon/veyon)** (`v4.11.7`, © Tobias Junghans / Veyon Solutions), и распространяется под лицензией **GNU General Public License v2.0 or later (GPLv2+)** — см. файл [COPYING](COPYING).
