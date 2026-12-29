# KeyFlip changelog

[User guide](README.en.md) · [Русский](CHANGELOG.md)

## [0.5.2](https://github.com/aschyolkin/keyflip/releases/tag/v0.5.2)

- In Chrome and Chromium on X11, `Pause` and `Ctrl+Pause` can now work even when KeyFlip cannot preserve the clipboard formats. KeyFlip verifies the selection via AT-SPI or PRIMARY and types the replacement without overwriting the clipboard.
- When Chrome withholds text during word correction in a password field, KeyFlip clears the selection it made.

## [0.5.1](https://github.com/aschyolkin/keyflip/releases/tag/v0.5.1)

- In Konsole, `Ctrl+Pause` corrects selected text on the prompt row. When Codex handles the mouse itself on X11, KeyFlip checks its recent selection against the text before the caret. Dragging slightly past the end of the text also works.
- OpenClaude installed from `@twigpine/openclaude` supports `Pause` for words and `Ctrl+Pause` for selections.
- Before publishing packages, GitHub Actions checks both selection paths in Konsole and verifies that KeyFlip skips an unrelated Node.js process.

## [0.5.0](https://github.com/aschyolkin/keyflip/releases/tag/v0.5.0)

- The new Konsole option checks the visible word on demand for Bash, SSH, Docker, kubectl and tmux. It is off by default.
- When AT-SPI reports an intervening edit, Pause converts the word afresh even if the text and caret position match the previous result.
- Case cycling returns to lowercase for phrases such as `a b`.
- The zsh widget keeps the corrected text and displays a warning if the layout switch fails.
- Pressing Pause at the start of a line no longer moves the caret right in clipboard-only X11 fields.
- Before publishing packages, GitHub Actions tests Qt and Tk shortcuts and Konsole mode under Xvfb and runs the zsh widget tests.

## [0.4.2](https://github.com/aschyolkin/keyflip/releases/tag/v0.4.2)

- Fixed a blank tray icon after upgrading. KeyFlip sends Plasma the rendered icon in six sizes, so the panel can display it without restarting.

## [0.4.1](https://github.com/aschyolkin/keyflip/releases/tag/v0.4.1)

- Added a loop icon for light and dark panels. Pausing KeyFlip turns the loop gray and adds two bars.
- Released KeyFlip under the [GNU AGPL v3](LICENSE) (`AGPL-3.0-only`).

## [0.4.0](https://github.com/aschyolkin/keyflip/releases/tag/v0.4.0)

- Pressing `Ctrl+Pause` again restores the original text when KeyFlip can verify the correction and caret position.
- Added selection transliteration, application exclusions and diagnostics in the tray menu.
- The Fcitx5 module checks for stale selections and oversized replacements before deleting text.
