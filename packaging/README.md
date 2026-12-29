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

В [Releases](https://github.com/aschyolkin/keyflip/releases/latest) скачайте из **Assets** пакет своей системы и файл `SHA256SUMS`. Для Ubuntu и Debian выберите DEB с названием дистрибутива в имени.

В [GitHub Packages](https://github.com/aschyolkin/keyflip/pkgs/container/keyflip) те же файлы хранятся вместе как публичный OCI-артефакт. Скачайте их с помощью [ORAS](https://oras.land/) в отдельный каталог. Авторизация не нужна. Чтобы получить конкретную версию, замените `:latest` на тег выпуска, например `:v0.4.1`.

```bash
oras pull ghcr.io/aschyolkin/keyflip:latest -o keyflip-packages
cd keyflip-packages
sha256sum --check SHA256SUMS
```

Для сборки из GitHub Actions откройте **Packages**, выберите успешный запуск и скачайте артефакт нужной системы. После распаковки перейдите в каталог с пакетом и выполните

```bash
sha256sum --check ./*.sha256
```

Для одного пакета из GitHub Releases выполните

```bash
sha256sum --check --ignore-missing SHA256SUMS
```

Убедитесь, что проверен именно нужный файл. Выберите команду для своей системы в каталоге с одним пакетом KeyFlip.

| Система | Команда установки |
| --- | --- |
| Ubuntu 24.04 | `sudo apt install ./keyflip_*_ubuntu24.04_amd64.deb` |
| Debian 13 | `sudo apt install ./keyflip_*_debian13_amd64.deb` |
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

В GitHub Actions контейнер Ubuntu сначала пробует зеркало Azure. При ошибке загрузки он возвращается к источникам из образа. Проверка подписей APT остаётся включённой. Локальная сборка использует штатные источники контейнера.

## Выпустить версию

Записывайте изменения в [историю версий](../CHANGELOG.md) и [английскую версию](../CHANGELOG.en.md). В обоих README обновляйте инструкции по использованию программы без списка изменений.

Чтобы выпустить новую версию, увеличьте `VERSION` в `CMakeLists.txt` и отправьте коммит в `main`. Публикация требует успешной сборки и проверки установки на четырёх системах, CTest, проверок KWin Wayland, Fcitx5, [X11 и zsh](../.github/workflows/x11.yml). В Xvfb проверяются поля Qt и Tk, правка в Bash и блокировка замены на тестовых запросах пароля в Konsole. После этого workflow создаёт тег вида `v0.4.1` и публикует файлы в Releases и GitHub Packages. В GHCR тег `latest` соответствует последнему основному выпуску, а `main` - последней опубликованной сборке ветки.

Следующий коммит с той же версией получает отдельный предварительный выпуск `build-0.4.1-<12 знаков SHA>`. Если за время сборки ветка ушла вперёд, устаревшая сборка остаётся в Actions. Для pull request доступны только артефакты Actions. При отправке тега `v*` версия должна совпасть с CMake.

Для повторной публикации запустите **Actions → Packages → Run workflow** на `main` или теге версии. Если релиз уже создан, публикация в GHCR использует его файлы с проверкой SHA256. Workflow повторно скачивает OCI-артефакт и сверяет его с файлами выпуска перед обновлением общих тегов.

KeyFlip распространяется по [GNU AGPL v3](../LICENSE) (`AGPL-3.0-only`). В Arch Linux текст лицензии находится в `/usr/share/licenses/keyflip/LICENSE`, в пакетах DEB и RPM - в `/usr/share/doc/keyflip/copyright`.
