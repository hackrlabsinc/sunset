# Contributing

## Commands

Run these from the root of a checkout:

| Command | What it does |
| --- | --- |
| `nix run .#dev` | Opens the app and rebuilds it on every save |
| `nix run .#build` | Builds the app into `result/sunset` |
| `nix run .#test` | Runs the tests. Add a package or `-k TEXT` to pick some |
| `nix run .#lint` | Checks for mistakes and dead code |
| `nix run .#check` | Checks types, lints and tests |
| `nix develop` | Opens a shell with the compiler and libraries. With [nix-direnv](https://github.com/nix-community/nix-direnv), `direnv allow` does this for you |

## Without Nix

Install Blood 0.0.26, Clang, and these libraries with their headers: Fontconfig, FreeType, HarfBuzz, Little CMS 2, libheif, libjpeg, libwebp, libxcb, libxkbcommon, Wayland, wgpu-native 29 and zlib.

Then use `blood run sunset.main`, `blood test`, `blood lint` and `blood check`.

## Packages

| Package | What it holds |
| --- | --- |
| `shape` | Paths and what changes them |
| `graphics` | Work on the graphics card |
| `paint` | Pixels: brushes, filters, adjustments, selections and warps |
| `lettering` | Fonts and the layout of text |
| `document` | Layers, history, and drawing a document |
| `files` | Reading and writing file formats |
| `app` | The window, tools and panels |
