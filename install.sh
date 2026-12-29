#!/bin/bash
set -euo pipefail

usage() {
    cat <<'HELP'
./install.sh [--qt 5|6] [--zsh] [--code] [--cursor]
./install.sh --uninstall [--zsh] [--code] [--cursor]

Сборка, тесты и установка KeyFlip в ~/.local без sudo.
  --qt 5|6     Версия Qt и KDE Frameworks (по KDE_SESSION_VERSION, иначе 6).
  --zsh        Подключить виджеты в ~/.zshrc.
  --code       Установить расширение для VS Code.
  --cursor     Установить расширение для Cursor.
  --uninstall  Удалить программу и только указанные интеграции.
               Настройки и запись автозапуска сохраняются.
HELP
}

fail() {
    printf 'KeyFlip: %s\n' "$*" >&2
    exit 1
}

uninstall=false
zsh=false
qt=
editors=()
while (( $# )); do
    case $1 in
        --qt)
            [[ ${2:-} == 5 || ${2:-} == 6 ]] || fail 'Укажите --qt 5 или --qt 6.'
            qt=$2
            shift ;;
        --zsh) zsh=true ;;
        --code|--cursor) editors+=("${1#--}") ;;
        --uninstall) uninstall=true ;;
        -h|--help) usage; exit 0 ;;
        *) fail "Неизвестный параметр $1. См. --help." ;;
    esac
    shift
done

[[ ${HOME:-} == /* && $HOME != / && -d $HOME && $HOME != *[[:cntrl:]]* ]] ||
    fail 'Нужен абсолютный путь к домашнему каталогу в HOME.'
prefix=$HOME/.local
data=${XDG_DATA_HOME:-$prefix/share}
[[ $data == /* && $data != / && $data != *[[:cntrl:]]* ]] || fail 'Проверьте XDG_DATA_HOME.'
binary=$prefix/bin/keyflip
desktop=$data/applications/org.keyflip.KeyFlip.desktop
widget=$prefix/share/keyflip/keyflip.zsh
icons=$data/icons/hicolor/scalable/apps
icon_names=(keyflip keyflip-dark keyflip-paused keyflip-paused-dark)
license=$prefix/share/doc/keyflip/copyright
rc=$HOME/.zshrc
hook='[[ ! -r "$HOME/.local/share/keyflip/keyflip.zsh" ]] || source "$HOME/.local/share/keyflip/keyflip.zsh" # KeyFlip'

for editor in "${editors[@]}"; do
    command -v "$editor" >/dev/null || fail "Не найдена команда $editor в PATH."
done
if "$zsh" && [[ -e $rc || -L $rc ]]; then
    [[ -f $rc && -r $rc && -w $rc ]] || fail "Невозможно изменить $rc."
fi

legacy=("$binary" "$desktop" "$widget")
files=("${legacy[@]}" "$license")
for name in "${icon_names[@]}"; do files+=("$icons/$name.svg"); done
manifest=$prefix/share/keyflip/install.sha256
[[ ! -L $manifest && ( ! -e $manifest || -f $manifest ) ]] || fail "Проверьте $manifest."
existing=()
for file in "${files[@]}"; do
    [[ ! -L $file && ( ! -e $file || -f $file ) ]] || fail "Проверьте $file."
    if [[ -f $file ]]; then existing+=("$file"); fi
done
conflict=false
if [[ -f $manifest ]]; then
    # Before 0.4.1 the manifest covered just the binary, desktop file and widget.
    if (( ${#existing[@]} == ${#legacy[@]} )) && sha256sum -- "${legacy[@]}" | cmp -s - "$manifest"; then
        :
    elif ! sha256sum -- "${files[@]}" | cmp -s - "$manifest"; then
        conflict=true
    fi
elif (( ${#existing[@]} )); then
    conflict=true
fi

update_extensions() {
    local failed=0 editor
    for editor in "${editors[@]}"; do
        if ! "$editor" "$@"; then
            echo "KeyFlip: проверьте расширение в $editor." >&2
            failed=1
        fi
    done
    return "$failed"
}

if "$uninstall"; then
    [[ -z $qt ]] || fail 'При удалении --qt не нужен.'
    if "$conflict"; then fail 'Обнаружены сторонние или изменённые файлы. Удаление отменено.'; fi
    update_extensions --uninstall-extension keyflip-local.keyflip ||
        fail 'Не все расширения удалены. Программа сохранена.'
    if "$zsh" && [[ -f $rc ]]; then
        # Delete only the exact line added by this script, preserving symlinks.
        if match=$(grep -nFx -m1 "$hook" "$rc"); then
            sed -i --follow-symlinks "${match%%:*}d" "$rc"
        fi
    fi
    if [[ -f $manifest ]]; then rm -f -- "${files[@]}" "$manifest"; fi
    rmdir -- "${widget%/*}" "${license%/*}" 2>/dev/null || true
    echo 'KeyFlip удалён. Настройки и запись автозапуска сохранены.'
    exit 0
fi

if [[ -z $qt ]]; then
    qt=6
    if [[ ${KDE_SESSION_VERSION:-} == 5 ]]; then qt=5; fi
fi
root=$(cd -- "$(dirname -- "$0")" && pwd)
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
if (( ${#editors[@]} )); then
    python3 "$root/integrations/package-vscode.py" "$build/keyflip.vsix"
fi

echo "Сборка KeyFlip с Qt $qt и KF$qt. Выбрать другую версию можно через --qt."
cmake -S "$root" -B "$build" -G Ninja -DKEYFLIP_QT_MAJOR="$qt" \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-4}"
ctest --test-dir "$build" --output-on-failure

# Quote Exec for the desktop launcher, then escape backslashes for the file.
exe=${binary//\\/\\\\}
exe=${exe//\"/\\\"}
exe=${exe//\$/\\\$}
exe=${exe//\`/\\\`}
exe=${exe//%/%%}
while IFS= read -r line; do
    case $line in
        Exec=*) printf 'Exec="%s" --settings\n' "${exe//\\/\\\\}" ;;
        *) printf '%s\n' "$line" ;;
    esac
done < "$root/org.keyflip.KeyFlip.desktop" > "$build/keyflip.desktop"

if "$conflict" && (( ${#existing[@]} )); then
    mkdir -p -- "${widget%/*}"
    backup=$(mktemp -d "${widget%/*}/backup.XXXXXXXX")
    cp -p -- "${existing[@]}" "$backup/"
    echo "Предыдущие файлы сохранены в $backup"
fi
install -DTm755 "$build/keyflip" "$binary"
install -DTm644 "$root/integrations/keyflip.zsh" "$widget"
install -DTm644 "$build/keyflip.desktop" "$desktop"
install -DTm644 "$root/LICENSE" "$license"
for name in "${icon_names[@]}"; do
    install -DTm644 "$root/icons/$name.svg" "$icons/$name.svg"
done
sha256sum -- "${files[@]}" > "$build/install.sha256"
install -DTm644 "$build/install.sha256" "$manifest"

if "$zsh"; then
    if [[ -f $rc ]] && grep -Eq '^[^#]*(^|[[:space:];|&])(source|[.])[[:space:]]+[^#]*keyflip\.zsh' "$rc"; then
        echo "В $rc уже есть keyflip.zsh. Файл сохранён без изменений."
    else
        if [[ -s $rc && -n $(tail -c 1 "$rc") ]]; then printf '\n' >> "$rc"; fi
        printf '%s\n' "$hook" >> "$rc"
    fi
    echo 'Откройте новую вкладку zsh.'
fi
update_extensions --install-extension "$build/keyflip.vsix" --force ||
    fail 'Программа установлена. Повторите установку с флагами нужных расширений после исправления ошибки.'
printf 'Запуск: %q --settings\n' "$binary"
