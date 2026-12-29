#!/bin/bash
# Run from the source root. The editor commands below only inspect the VSIX.
set -euo pipefail
sandbox=$(mktemp -d)
trap 'rm -rf -- "$sandbox"' EXIT
export HOME="$sandbox/test home" PATH="$sandbox/bin:$PATH"
export XDG_CONFIG_HOME="$HOME/.config" XDG_DATA_HOME="$HOME/custom data"
export XDG_CACHE_HOME="$HOME/.cache"
mkdir -p "$sandbox/bin" "$XDG_CONFIG_HOME"
cat > "$sandbox/bin/code" <<'STUB'
#!/bin/bash
set -euo pipefail
if [[ ${FAIL_EDITOR:-} == "${0##*/}" ]]; then exit 1; fi
case $1 in
    --install-extension) python3 -m zipfile -t "$2" ;;
    --uninstall-extension) [[ $2 == keyflip-local.keyflip ]] ;;
    *) exit 1 ;;
esac
echo "${0##*/} $1" >> "$HOME/editors"
STUB
chmod +x "$sandbox/bin/code"
ln -s code "$sandbox/bin/cursor"
printf 'export KEEP=1\n' > "$sandbox/original"
cp "$sandbox/original" "$HOME/zshrc"
ln -s zshrc "$HOME/.zshrc"
echo settings > "$XDG_CONFIG_HOME/keyfliprc"

if ./install.sh --qt 7; then exit 1; fi
binary=$HOME/.local/bin/keyflip
mkdir -p "${binary%/*}"
echo unrelated > "$binary"
if ./install.sh --uninstall; then exit 1; fi
[[ $(cat "$binary") == unrelated ]]
./install.sh "$@" --zsh --code --cursor
grep -Fxq unrelated "$HOME"/.local/share/keyflip/backup.*/keyflip
desktop=$XDG_DATA_HOME/applications/org.keyflip.KeyFlip.desktop
widget=$HOME/.local/share/keyflip/keyflip.zsh
[[ $(printf Ghbdtn | "$binary" --filter word) == Привет ]]
grep -Fxq "Exec=\"$binary\" --settings" "$desktop"
grep -Fxq 'Icon=keyflip' "$desktop"
icons=$XDG_DATA_HOME/icons/hicolor/scalable/apps
license=$HOME/.local/share/doc/keyflip/copyright
cmp LICENSE "$license"
for icon in icons/*.svg; do cmp "$icon" "$icons/${icon##*/}"; done
cmp integrations/keyflip.zsh "$widget"
# Simulate an upgrade from the three-file manifest shipped in 0.4.0.
sha256sum "$binary" "$desktop" "$widget" > "$HOME/.local/share/keyflip/install.sha256"
rm "$license" "$icons"/keyflip*.svg
./install.sh "$@" --zsh
cmp LICENSE "$license"
for icon in icons/*.svg; do cmp "$icon" "$icons/${icon##*/}"; done
backups=("$HOME/.local/share/keyflip"/backup.*)
[[ ${#backups[@]} == 1 ]]
[[ $(grep -c 'keyflip\.zsh' "$HOME/.zshrc") == 1 ]]
if FAIL_EDITOR=code ./install.sh --uninstall --code; then exit 1; fi
[[ -x $binary ]]
echo changed >> "$widget"
if ./install.sh --uninstall; then exit 1; fi
grep -q changed "$widget"
cp integrations/keyflip.zsh "$widget"
./install.sh --uninstall
[[ ! -e $binary && ! -e $desktop && ! -e $widget && ! -e $license ]]
for icon in icons/*.svg; do [[ ! -e $icons/${icon##*/} ]]; done
grep -q 'keyflip\.zsh' "$HOME/.zshrc"
./install.sh --uninstall --zsh --code --cursor
[[ -L $HOME/.zshrc && $(cat "$XDG_CONFIG_HOME/keyfliprc") == settings ]]
cmp "$sandbox/original" "$HOME/.zshrc"
diff - "$HOME/editors" <<'EXPECTED'
code --install-extension
cursor --install-extension
code --uninstall-extension
cursor --uninstall-extension
EXPECTED
