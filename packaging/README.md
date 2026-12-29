# Пакеты KeyFlip для x86_64

[Workflow Packages](../.github/workflows/packages.yml) собирает четыре пакета из одной версии в `CMakeLists.txt`.

| Система | Образ Docker | Qt / KDE Frameworks | Формат |
| --- | --- | --- | --- |
| Ubuntu 24.04 | `ubuntu:24.04` | 5 | DEB |
| Debian 13 | `debian:13` | 6 | DEB |
| Fedora KDE 44 | `fedora:44` | 6 | RPM |
| Arch Linux | `archlinux:base` | 6 | pkg.tar.zst |

Все пакеты содержат программу, пункт меню, виджет zsh и модуль Fcitx5. Для словаря русской пунктуации установите `hunspell-ru`. В Arch для использования модуля нужен `fcitx5`.

## Получить и проверить пакет

В GitHub Actions откройте **Packages**, выберите успешный запуск и скачайте артефакт нужной системы. После распаковки перейдите в каталог с пакетом и выполните

```bash
sha256sum --check ./*.sha256
```

Если скачали пакет из GitHub Releases, сохраните рядом `SHA256SUMS` из того же выпуска. В каталоге с пакетом выполните

```bash
sha256sum --check --ignore-missing SHA256SUMS
```

Убедитесь, что проверен именно нужный файл. Выберите команду для своей системы в каталоге с одним пакетом KeyFlip.

| Система | Команда установки |
| --- | --- |
| Ubuntu или Debian | `sudo apt install ./keyflip_*.deb` |
| Fedora KDE | `sudo dnf install ./keyflip-*.rpm` |
| Arch Linux | `sudo pacman -U ./keyflip-*.pkg.tar.zst` |

## Проверить сборку локально

Запускайте команды из корня репозитория на x86_64. Укажите образ из таблицы. Скрипты устанавливают системные пакеты и рассчитаны на одноразовые контейнеры.

```bash
image=debian:13
out=$(mktemp -d "$PWD/build-packages.XXXXXXXX")
docker run --rm -v "$PWD:/src:ro" -v "$out:/out" "$image" bash /src/packaging/build.sh
docker run --rm -v "$PWD/packaging:/scripts:ro" -v "$out:/out:ro" "$image" bash /scripts/smoke.sh
printf '%s\n' "$out"
```

Сборка запускает CTest, включая тест раскладок с имитацией сервиса KDE в отдельном сеансе D-Bus. Второй контейнер устанавливает пакет без сборочных зависимостей, проверяет файлы интеграций и преобразование `Ghbdtn` в `Привет` через `/usr/bin/keyflip --filter word`. Работу графического интерфейса и горячих клавиш проверяйте в сеансе Plasma.

## Выпустить версию

Проверки запускаются для pull request, при отправке изменений в `main` и вручную через **Actions → Packages → Run workflow**. Эти запуски сохраняют пакеты и суммы SHA256 в артефактах.

При отправке тега вида `v0.3.0` workflow сверяет тег с версией проекта. После успешной проверки всех четырёх пакетов он создаёт GitHub Release с пакетами и общим `SHA256SUMS`. Существующие выпуски автоматически не перезаписываются.

Лицензия проекта пока не указана. В RPM поле `License` содержит `unknown`, в Arch список лицензий пуст. Перед публикацией уточните условия распространения.
