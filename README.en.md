# KeyFlip

[Русский](README.md) · **English** · [Changelog](CHANGELOG.en.md) · [AGPL-3.0-only](LICENSE)

Fix text you already typed in the wrong keyboard layout on KDE Plasma. KeyFlip maps standard US QWERTY and Russian ЙЦУКЕН keys in both directions. KeyFlip is experimental. Plasma 5 on X11 has the broadest test coverage.

Typed `test Ghbdtn`? Press **Pause** to get `test Привет`. Press it again to get `test Ghbdtn` back. By default KeyFlip also switches the active keyboard layout so you can keep typing.

[Installation](#installation) · [Tested environments](#tested-environments) · [Settings](#settings) · [Troubleshooting](#troubleshooting) · [Build and test](#build-and-test)

## Download a prebuilt package

[Download the latest release](https://github.com/aschyolkin/keyflip/releases/latest) · [All builds](https://github.com/aschyolkin/keyflip/releases) · [GitHub Packages](https://github.com/aschyolkin/keyflip/pkgs/container/keyflip) · [GitHub Actions](https://github.com/aschyolkin/keyflip/actions/workflows/packages.yml)

Under **Releases → Assets**, download the package for your distribution and `SHA256SUMS`. Ubuntu and Debian have separate DEB files. Run `sha256sum --check --ignore-missing SHA256SUMS` in the download directory and check that your file passed. You can download release files without a GitHub account.

After the current commit on `main` passes the package checks, GitHub Actions publishes the same files to Releases and GitHub Packages. Each new CMake version gets a tag such as `v0.4.1`. Later builds of that version are marked **Pre-release**. To download all four packages and checksums from GitHub Packages, run `oras pull ghcr.io/aschyolkin/keyflip:latest`. Use `:main` for the latest build of the branch.

To pin a specific version, use a tag such as `oras pull ghcr.io/aschyolkin/keyflip:v0.4.1`. The package is public. Only Actions artifacts require a GitHub login. To use one, choose a successful **Packages** run and extract the archive for your distribution under **Artifacts**. All packages target x86_64. Run `sha256sum --check ./*.sha256` in the extracted directory before installing.

| System | Artifact | Install from the extracted directory |
| --- | --- | --- |
| Ubuntu 24.04 / Plasma 5 | `keyflip-ubuntu-24.04-qt5-x86_64` | `sudo apt install ./keyflip_*.deb` |
| Debian 13 / Plasma 6 | `keyflip-debian-13-qt6-x86_64` | `sudo apt install ./keyflip_*.deb` |
| Fedora KDE 44 | `keyflip-fedora-44-qt6-x86_64` | `sudo dnf install ./keyflip-*.rpm` |
| Arch Linux | `keyflip-arch-qt6-x86_64` | `sudo pacman -U ./keyflip-*.pkg.tar.zst` |

Start KeyFlip from the KDE application menu. Right-click its tray icon and check “Запускать KeyFlip при входе в систему” to enable autostart. Double Shift and the Fcitx5 fallback are off by default. Install `hunspell-ru` for word punctuation support. See below for zsh and editor setup.

## Shortcuts

| Default shortcut | Action | Example |
| --- | --- | --- |
| `Pause` | Fix the last word to the left of the caret | `руддщ` → `hello` |
| `Ctrl+Pause` | Convert the selected text | `Ghbdtn vbh` → `Привет мир` |
| `Shift+Pause` | Change the case of the selection or the last word | `hello` → `HELLO` |
| Unassigned | Transliterate selected text | `Привет` → `Privet` |

To fix a word in the middle of a sentence, select it and press `Ctrl+Pause`. Use this shortcut whenever you have a selection. KeyFlip preserves trailing spaces and tabs. Whitespace separates words, so adjacent punctuation can change too.

- **Undo a selection correction.** Press `Ctrl+Pause` again, even if the selection disappeared. KeyFlip checks the result and caret position. It keeps one pair of fragments in memory, up to 4096 characters each in regular fields. Undo is available for up to a minute in AT-SPI, the editor extension and zsh, or 10 seconds in Fcitx5. The zsh widget also clears its state on line changes or completion. Clipboard-only X11 fields need the selection to remain active. Disable this option under “Обработка текста” if desired.
- **Transliterate a selection.** Assign a free shortcut such as `F8` under “Основные”. Select `Привет` and press the shortcut to get `Privet`. The keyboard layout stays unchanged. The predominant alphabet determines the direction. Reverse transliteration is ambiguous, so repeating the command restores the original where possible.

KeyFlip remembers one pair of word variants for repeated presses. In regular fields the pair is valid for up to one minute when the text and position match. A text change reported through AT-SPI invalidates the pair even if the new word matches the previous result. Clipboard-only X11 fields have limited identity information. Navigation keys and clicks invalidate the cached pair, but programmatic changes within a window can go undetected.

## Installation

[Package builds and checksums](packaging/README.md) cover Ubuntu 24.04, Debian 13, Fedora 44 and Arch Linux. They include the Fcitx5 module. The per-user installer below omits the module. Avoid mixing a local installation with a system package.

Enable the standard **English (US)** and **Russian** layouts in KDE System Settings. Keep your usual keyboard layout shortcut. Run `echo "$XDG_SESSION_TYPE"` in a terminal to check the session type.

### 1. Install build dependencies

On Ubuntu 24.04 with Plasma 5, run the following in a KDE session.

```bash
sudo apt install git build-essential cmake ninja-build pkg-config qtbase5-dev libqt5svg5 \
    libkf5config-dev libkf5globalaccel-dev libatspi2.0-dev at-spi2-core \
    libxkbcommon-dev libx11-dev libxres-dev libxtst-dev libxi-dev libxcb1-dev xkb-data hunspell-ru
```

For Debian 13 with Plasma 6, use the Qt 6 and KF6 development packages.

```bash
sudo apt install git build-essential cmake ninja-build pkg-config qt6-base-dev qt6-declarative-dev qt6-svg-plugins \
    libkf6config-dev libkf6globalaccel-dev libatspi2.0-dev at-spi2-core \
    libxkbcommon-dev libx11-dev libxres-dev libxtst-dev libxi-dev libxcb1-dev xkb-data hunspell-ru
```

Direct ZLE editing requires zsh. Bash and SSH have a separate [Konsole mode](#konsole). The editor extensions require Python 3 and the corresponding `code` or `cursor` command on your PATH.

### 2. Install for the current user

```bash
git clone https://github.com/aschyolkin/keyflip.git
cd keyflip
./install.sh
~/.local/bin/keyflip --settings
```

Run the installer as your regular user. It builds in a temporary directory, runs CTest and installs the executable, zsh widget and application menu entry under `~/.local`. It selects the Qt and KDE Frameworks version from `KDE_SESSION_VERSION`, defaulting to 6. Pass `--qt 5` or `--qt 6` to override it.

Add flags for the integrations you use. For example, to enable Konsole, VS Code and Cursor together, run the installer with all three flags.

```bash
./install.sh --zsh --code --cursor
```

| Flag | Effect |
| --- | --- |
| `--zsh` | Adds a line to `~/.zshrc` to load the widget if it is missing. Open a new zsh tab |
| `--code` | Builds a local VSIX package and installs it into VS Code |
| `--cursor` | Installs the same VSIX into Cursor |

Without these flags the installer leaves your shell and editor configuration alone. If the editor was already running, use `Developer: Reload Window` in the command palette. Choose a local zsh profile in the integrated terminal. If you use a custom `ZDOTDIR`, source the widget from your own startup file.

### 3. Check the result

Type `test Ghbdtn` in an empty document using the US layout. Press `Pause` twice. Select just `Ghbdtn`, press `Ctrl+Pause`, then `Shift+Pause`. The first word should stay unchanged. At a zsh prompt, try `echo Ghbdtn` without pressing Enter.

## Tested environments

Integration tests ran in isolated X11 sessions under Xvfb on Ubuntu 24.04 with Qt 5.15.13. The table covers the fields and actions exercised in those tests. Other versions, widgets and sites can handle shortcuts differently.

| Application | Verified behavior | Requirements |
| --- | --- | --- |
| Plasma 5.27.12, Kickoff | Application launcher search, repeated Pause, selection and case, with and without AT-SPI | Standard KDE application launcher |
| Qt 5 QLineEdit | All four actions, undo after selection collapse, exclusions, trailing spaces, emoji before the word, password field skipped | AT-SPI |
| Kate 23.08.5 | Word, selection and case in a document | X11 |
| Konsole 23.08.5, zsh 5.9 | Command line, 10 consecutive Pause presses, terminal started before KeyFlip | `--zsh` |
| Konsole 23.08.5, Bash, tmux and OpenSSH | Word correction, repeat and case changes. SSH was tested with a local test server running Bash. Docker and kubectl were simulated only | X11, AT-SPI, Konsole mode |
| Konsole 23.08.5, Codex 0.180.0, OpenCode 2.6.6, Claude Code 2.1.334 | Prompt word, repeated press, layout and case changes | AT-SPI, D-Bus |
| Konsole 23.08.5, Codex 0.180.0, OpenClaude 0.40.0 | Mouse selection with Ctrl+Pause, word correction with Pause | X11, AT-SPI, D-Bus |
| Google Chrome 159 | The three default shortcuts in HTML input, textarea and contenteditable on a test page. Password input stayed unchanged | X11 |
| LibreOffice Writer 24.2.7 | Plain document text, reverse conversion, case, Ctrl+Pause without a selection | X11 |
| VS Code 1.149.1 | Transliteration, undo after selection collapse, exclusions and repeated presses in a file with one caret. 10 Pause presses in integrated local zsh | `--code`, plus `--zsh` for the terminal |
| Cursor 1.7.54 | Pause in a file and local zsh. The three default shortcuts in Find and a chat draft | `--cursor`, plus `--zsh` for the terminal |
| FreeLens 2.1.0 | Catalog search, local zsh, focus returning from the terminal to search | `--zsh` for the terminal |
| Tk Entry | The three default shortcuts and invalidation of the last correction when switching fields in one window | Optional X11 mode |

Tests also verified clipboard text preservation with Klipper in Chrome and Writer, and HTML clipboard preservation in Chrome. Virtual KWin Wayland 5.27 and 6.3.6 sessions verified D-Bus layout switching and the `--switch` filter. An isolated Fcitx5 client verified ten consecutive swaps, selection changes, double Shift, focus loss and skipping protected fields. The Qt 5 field test also verifies ten presses on an ambiguous word and double Shift. Plasma 6 application coverage remains limited. On Wayland, KeyFlip uses AT-SPI for text access and KWin over D-Bus for layout switching. The X11 fallback is disabled there. Some fields, especially webviews and custom editors, may be inaccessible. The Fcitx5 test also covers long UTF-8 results, stale selections, undo, excluded programs and buffer expiry.

## Settings

A blue and teal loop in the tray means KeyFlip is active. When paused, the loop turns gray and two bars appear next to it.

Right-click the tray icon for settings. Left-click for pause, exclusions, diagnostics, settings and quit. If the icon is hidden, launch KeyFlip again from the application menu. The application UI is in Russian.

![KeyFlip settings](docs/settings.png)

[Text handling](docs/text.png) · [Exclusions](docs/exclusions.png) · [Diagnostics](docs/diagnostics.png)

- Assign alternative shortcuts if your keyboard lacks Pause. Save to apply the changes.
- The default cycle is `hello world` → `HELLO WORLD` → `Hello world` → `Hello World` → `hello world`. Duplicate forms are skipped, for example `a b` → `A B` → `A b` → `a b`. Disable “Менять регистр по кругу” to invert each letter individually.
- Layout switching after a correction and reselecting converted text can be disabled independently.
- Autostart is opt-in. The configuration is in `~/.config/keyfliprc` and the autostart entry is in `~/.config/autostart/keyflip.desktop`. KDE also keeps shortcut registrations in KGlobalAccel.

### Additional settings

- **Application exclusions.** Left-click the tray icon and choose “Исключить” next to the application name. Use the same menu to remove an exclusion. The “Исключения” tab accepts one identifier per line, such as `kate` or `org.kde.kate`. If exclusions are configured and the application cannot be identified, KeyFlip skips the command.
- **Diagnostics.** The tray menu and settings show the version, session type, layout, AT-SPI status and Fcitx5 module availability. Diagnostics contain no typed text.
- **Trailing periods and commas.** When you request a word conversion, KeyFlip can check Russian headwords in the system Hunspell `ru_RU.dic` file. For example, `ghbdtn,` becomes `привет,` and `rke,` becomes `клуб`. The longest match wins. Unknown words and missing dictionaries use literal key mapping. Selections always use literal mapping. This option can be disabled.
- **Double Shift** is optional. Two complete taps within 400 ms trigger a word correction. X11 uses XInput2. Wayland requires the KeyFlip module for Fcitx5 and a client that forwards Shift events.
- **Fcitx5 fallback** is disabled by default. Install Fcitx5, select it in KDE input method settings, restart the session if required and check that the KeyFlip module is loaded. Enable the fallback in KeyFlip settings. The default mode requires the client to provide surrounding text. Password, sensitive and terminal contexts and active preedit are skipped. The module cannot confirm the edit in the client or restore a selection. Try it on sample text first.

### Konsole

This mode is off by default. Right-click the tray icon, open the Konsole tab, enable visible word correction and save. No server installation is needed. The mode targets Bash, SSH, Docker, kubectl and tmux in Konsole. Local zsh keeps using ZLE. Other terminals and input fields are unaffected.

![Konsole settings](docs/konsole.png)

Type `echo ghbdtn` without pressing Enter and wait for the text to appear. Press `Pause` to fix the word or `Shift+Pause` to change its case. Selections are unsupported. The visible row must include a recognized prompt ending in `$`, `#`, `%` or `❯` followed by a space, and a word of up to 64 characters. Wrapped lines, custom prompts and unsupported characters can prevent correction.

On demand, KeyFlip checks the visible row via AT-SPI, verifies the tab and caret, sends deletions and text without Enter and checks the result. It does not use the clipboard. On X11, one pair of word variants is kept for up to 10 seconds for exact reversal. Focus loss, clicks, Enter and navigation keys reset the pair. On Wayland each press converts the visible word again.

**Do not use this mode for passwords or secrets.** KeyFlip does not assemble hidden input into words. It skips common password prompts and masks. Over SSH, program output can resemble a shell prompt. Disable input broadcasting to other tabs, wait for the result and check the line before pressing Enter. Latency or a context switch could redirect the edit.

## Troubleshooting

1. Check both keyboard layouts, the tray pause state and global shortcut conflicts in KDE. Try an empty Kate document.
2. **Konsole and FreeLens.** Open a fresh local zsh tab. To enable the widget once in the current tab, run `source "$HOME/.local/share/keyflip/keyflip.zsh"`. For a system installation use `/usr/share/keyflip/keyflip.zsh`. KeyFlip edits the active ZLE command buffer. The mark and cursor define a ZLE selection. The mouse generally selects terminal output. Use one Konsole window per process. For SSH in Konsole see [Konsole mode](#konsole).
   - If zsh reports a layout switch failure, the corrected text stays on the command line. Check the KDE layout before you continue typing.
   - **Codex, OpenClaude, OpenCode and Claude Code in Konsole.** Place the caret after a word on the row containing the client prompt. Use `Pause` to fix the layout or `Shift+Pause` to change case. No zsh widget is required. Disable Konsole's Copy Input to other tabs to avoid sending edits to them too.
   - **Mouse selection.** Keep the caret on the prompt row. Drag across the text from left to right and press `Ctrl+Pause`. If the client handles the mouse, hold `Shift` while dragging to select in Konsole, then release it before pressing the shortcut. Select the text again to convert it back.
   - **Codex on X11.** If Konsole reports no selection, KeyFlip can use a fresh X11 selection (PRIMARY) owned by the foreground Codex process. Press the shortcut within 10 seconds. KeyFlip matches the selection against the text immediately before the caret and sends a bracketed paste without backspaces. Avoid rows with collapsed pastes or images.
   - KeyFlip verifies the process, tab and visible prompt, edits via Konsole D-Bus and checks the result via AT-SPI. Wait for the edit to finish before typing. The span from the start of the selection to the caret is limited to 256 printable ASCII or Russian characters, including `№`. Wrapped continuations and multiline selections are unsupported.
3. **VS Code and Cursor.** Check that `keyflip-local.keyflip` is enabled. Reserve `Alt+Pause`, `Ctrl+Alt+Pause`, `Shift+Alt+Pause` and `Alt+Insert` for communication with the extension. These internal bindings remain available in the editor even when the tray app is paused. Use a single caret in a file. Find and chat support depends on focus and field type. Update the extension to 0.4.0 and reload the editor window for the new commands.
4. **Other X11 applications.** Try “Пробовать в других приложениях X11 без AT-SPI” on a sample line first. This option is off by default. It checks copied text against the X11 selection and supports one line of up to 256 printable US/Russian characters. Turn it off if the application interprets keystrokes as commands.

## Text handling and privacy

KeyFlip runs locally. The primary method uses AT-SPI to check the field, focus and text. The extension edits documents through the editor API. The zsh widget edits the ZLE buffer and passes text to the filter through standard input. The previous word can remain in memory temporarily for reverse conversion.

The X11 fallback may select and copy text, simulate typing or paste the result. Keep focus in the same field until it finishes. If an operation fails, check the text and selection before typing again. Applications can reject a paste or change formatting and undo history. Without AT-SPI, word conversion depends on Home key behavior and is limited to 256 characters. Reselection is limited to 512 characters on a single line.

KeyFlip tries to restore plain text, HTML and RTF on the clipboard. Unknown formats, images, files or content over 4 MiB may cancel a fallback operation. In Chrome and Chromium on X11, if the clipboard cannot be saved, KeyFlip tries to verify the selection via AT-SPI or PRIMARY and type the replacement. If the address bar has an inline suggestion selected, dismiss it with `Backspace` before pressing `Pause`. Copied fragments can remain in Klipper history. **Avoid using these shortcuts on passwords or secrets.** Fields marked as protected through AT-SPI are skipped. Without that information, KeyFlip cannot reliably identify sensitive fields.

KeyFlip needs no access to `/dev/input` or `/dev/uinput`. Double Shift detection and invalidating repeats on X11, including in Konsole, use key and mouse events. Keys are not logged.

### Fcitx5 text safety

KeyFlip skips stale and potentially truncated selections. With a direct D-Bus client it splits long results at UTF-8 boundaries. On the native Wayland protocol it rejects results larger than 4000 bytes before deleting anything. Try a smaller selection in that case.

**The optional last-word buffer is off by default.** Enable the Fcitx5 fallback first, then “Отслеживать последнее слово через Fcitx5”. In fields without surrounding text, the module keeps one word in memory for up to 10 seconds after the last key, limited to 64 simple US/Russian characters including trailing spaces. It handles Backspace, focus loss and reported cursor moves. Only a manual word command sends Backspace events and the replacement. Without confirmation from the client a second correction requires new input.

If the application does not report a mouse click, the replacement may affect the wrong position. An unmarked password can enter the buffer. Leave tracking off when handling secrets. Test on a sample line first.

## Updating and removal

Quit KeyFlip from the tray, run `git pull --ff-only` in the project directory and repeat the installation with the same flags. Start KeyFlip again.

The installer compares existing files with checksums in `~/.local/share/keyflip/install.sha256`. It backs up manually installed or locally modified files under `~/.local/share/keyflip/backup.*` before updating them. A checksum mismatch stops uninstallation. If an editor extension fails to install, the main application stays installed.

Before removing KeyFlip, disable autostart and quit the application. Include only the integration flags you want to remove. For a full installation, run the following.

```bash
./install.sh --uninstall --zsh --code --cursor
```

Use `./install.sh --uninstall` for a basic installation. Settings and the autostart entry are retained. The `--zsh` flag removes only the line added by the installer.

## Build and test

Use C++20, CMake 3.20+ and matching versions of Qt and KDE Frameworks. For Plasma 6, replace `5` with `6` and use a separate build directory. The final command creates a DEB for the build system when the dpkg tools are installed.

```bash
cmake -S . -B build -G Ninja -DKEYFLIP_QT_MAJOR=5 -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
(cd build && cpack -G DEB)
```

Run `printf 'Ghbdtn' | ./build/keyflip --filter word` to check conversion without a GUI. Expected output is `Привет`.

The [tests](tests/) use temporary profiles. X11 tests require Xvfb, xauth, xdotool, xprop, setxkbmap, gdbus, busctl, python3-dbus, dbus-run-session, KGlobalAccel and the applications under test. The Kickoff test expects KWin X11, Plasma 5 and the default panel. Kickoff, Cursor and FreeLens tests require Landlock and a C compiler for isolation. Writer requires python3-uno and Tk requires python3-tk. The clipboard test uses Klipper and GTK 3 for Python. Run the wrapper from the project root.

```bash
tests/install.sh --qt 5
PATH="$PWD/build:$PATH" zsh -fic 'source tests/zsh.zsh' </dev/null
tests/run-x11.sh build
tests/run-x11.sh build tray dark
tests/run-x11.sh build tray light
for suite in kickoff kickoff-no-atspi kate konsole konsole-late konsole-clients konsole-shell chrome writer other clipboard vscode cursor freelens; do
    tests/run-x11.sh build "$suite" || break
done
```

To stress-test Konsole, run 100 bursts of 10 Pause presses spaced 15 ms apart. The test checks the word and cursor position after each press and the keyboard layout at the end of each burst.

```bash
KEYFLIP_TEST_BURSTS=100 tests/run-x11.sh build konsole
```

### Additional Wayland checks

Install `python3-gi gir1.2-atspi-2.0` for `konsole-clients` and `dbus-daemon python3-dbus python3-gi gir1.2-glib-2.0` for the CTest D-Bus test. Run `tests/wayland.sh build/keyflip --kwin` to test a virtual KWin session. To build the input module, install `libfcitx5core-dev libfcitx5utils-dev` and add `-DKEYFLIP_FCITX5=ON -DCMAKE_INSTALL_PREFIX=/usr` to CMake. See the [workflow](.github/workflows/wayland.yml) for the isolated Fcitx5 test.
