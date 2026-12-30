# Sunset

A free and open-source image editor and vector illustrator for Linux. Pixels and paths live in one document.

## Try it

You need Linux and [Nix](https://nixos.org/download/) with [flakes](https://wiki.nixos.org/wiki/Flakes) turned on. From a checkout:

```sh
nix run
```

Sunset is new, so keep backups of your work. The [feature list](docs/features.md) tells what works and what is missing.

## Contribute

Sunset is written in [Blood](https://blood-lang.org) 0.0.26 with [BloodyUI](https://github.com/hackrlabsinc/bloody-ui).

| Command | What it does |
| --- | --- |
| `nix run .#dev` | Opens the app and rebuilds it on every save |
| `nix run .#build` | Builds the app into `result/sunset` |
| `nix run .#test` | Runs the tests. Add a package or `-k TEXT` to pick some |
| `nix run .#lint` | Checks for mistakes and dead code |
| `nix run .#check` | Checks types, lints and tests |
| `nix develop` | Opens a shell with the compiler and libraries. With [nix-direnv](https://github.com/nix-community/nix-direnv), `direnv allow` does this for you |

Without Nix, install Blood 0.0.26, Clang, Fontconfig, FreeType, HarfBuzz, libxcb, libxkbcommon and Wayland. Then use `blood run sunset.main`, `blood test`, `blood lint` and `blood check`.

## License

[GPL 3 or later](LICENSE). © 2026 hackrlabs inc.
