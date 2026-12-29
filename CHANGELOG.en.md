# KeyFlip changelog

[User guide](README.en.md) · [Русский](CHANGELOG.md)

## [0.4.2](https://github.com/aschyolkin/keyflip/releases/tag/v0.4.2)

- Fixed a blank tray icon after upgrading. KeyFlip sends Plasma the rendered icon in six sizes, so the panel can display it without restarting.

## [0.4.1](https://github.com/aschyolkin/keyflip/releases/tag/v0.4.1)

- Added a loop icon for light and dark panels. Pausing KeyFlip turns the loop gray and adds two bars.
- Released KeyFlip under the [GNU AGPL v3](LICENSE) (`AGPL-3.0-only`).

## [0.4.0](https://github.com/aschyolkin/keyflip/releases/tag/v0.4.0)

- Pressing `Ctrl+Pause` again restores the original text when KeyFlip can verify the correction and caret position.
- Added selection transliteration, application exclusions and diagnostics in the tray menu.
- The Fcitx5 module checks for stale selections and oversized replacements before deleting text.
