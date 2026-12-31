<img src="docs/images/logo.svg" width="90" alt="">

# Sunset

A free and open-source image editor and vector illustrator for Linux. Pixels and shapes live in one document.

![A poster made from a photo, shapes and text](docs/images/poster.jpg)

- **Paint** and retouch with brushes, healing, cloning and liquify.
- **Draw** with a pen, shapes, gradients, patterns and text, and combine or bend what you drew.
- **Adjust** colors, masks, filters and effects at any time. The original pixels stay as they are.
- **Open and save** PSD, SVG, PDF and the usual picture formats.

| | |
| --- | --- |
| ![Editing the points of a shape](docs/images/shapes.jpg) | ![Painting the mask of a photo](docs/images/mask.jpg) |
| ![Curves on a photo](docs/images/curves.jpg) | ![Bending a photo with a mesh](docs/images/warp.jpg) |

## Try it

You need Linux and [Nix](https://nixos.org/download/) with [flakes](https://wiki.nixos.org/wiki/Flakes) turned on:

```sh
nix run github:hackrlabsinc/sunset
```

The first start takes a while, because it builds the app.

Sunset is new, so keep backups of your work. The [feature list](docs/features.md) tells what works and what is missing.

## Contribute

`nix run .#dev` opens the app and rebuilds it on every save, and `nix run .#check` runs all checks. [Contributing](docs/contributing.md) has the other commands and the steps without Nix.

Sunset is written in [Blood](https://blood-lang.org) with [BloodyUI](https://github.com/hackrlabsinc/bloody-ui).

## License

[GPL 3 or later](LICENSE). © 2026 hackrlabs inc. The photos in the screenshots are [CC0](docs/images/credits.md).
