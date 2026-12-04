# Ribbon command icons

Words, Stage and Sheets share these ribbon command icons. `KoRibbonIcons`
looks up the bundled Fluent Regular SVG first, then the installed Material
Symbols SVG. Callers can fall back to their desktop theme or action icon.

## Fluent Regular

- Upstream: https://github.com/microsoft/fluentui-system-icons
- Revision: `a3de63245b4fa49c30e20d9838593a105affe774`
- Files: 24 px Regular SVGs, renamed to Calligra's command symbol names
- License: MIT (see `fluent/LICENSE`)
- Copyright: Microsoft Corporation

CMake embeds the Fluent SVGs and their license in the `kowidgets` Qt resource.
The SVGs are used unmodified and tinted by `KoRibbonIcons` at render time.

## Material Symbols

- Set: Material Symbols (Outlined, weight 400, 24px grid)
- Upstream: https://github.com/google/material-design-icons
- Package: `@material-symbols/svg-400` 0.28.0, `outlined/` SVGs taken unmodified
- License: Apache License, Version 2.0 (see `LICENSES/Apache-2.0.txt`)
- Copyright: Google LLC

These files keep their upstream names and are installed to
`$DATADIR/calligra/icons/ribbon/`.

To use a different file for a command, change the name in the command table of
`KoRibbonIcons.cpp` in `libs/widgets/`.
