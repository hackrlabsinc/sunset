# Features

What Sunset does today, and what it doesn't do yet. The list is long because Sunset covers what people use a photo editor and a vector illustrator for.

## Pixels

| Area | What works |
| --- | --- |
| Layers | Groups, masks for pixels and shapes, clipping, locks, opacity and fill, 28 blend modes, smart objects, color and gradient layers |
| Effects | Shadows, glows, bevel and emboss, satin, color overlay, outline |
| Adjustments | 19 that stay editable, such as curves, levels, hue and saturation, selective color and color lookup |
| Filters | 69 that stay editable, each with its own strength, blend mode and mask |
| Painting | Brush, mixer brush, eraser, clone, healing, spot healing, patch, red eye, dodge, burn, sponge, smudge, blur, sharpen, bucket and gradient |
| Selections | Rectangle, ellipse, three lassos, wand, quick selection, object and subject selection, color range, channels, sharp parts, refine edge, selections kept for later |
| Warps | Transform, distort, warp styles, mesh warp, puppet warp, liquify, content-aware resize, perspective crop, fill from surroundings |

Pixels have 16 bits per color.

## Shapes

| Area | What works |
| --- | --- |
| Drawing | Pen, free pen, shape brush, rectangles with round corners, ellipses, polygons, stars, lines, arcs, spirals, grids, flares |
| Paths | Unite, subtract, intersect, exclude, divide, compound paths, shape builder, knife, scissors, path eraser, offset, simplify, join, align points |
| Strokes | Dashes, arrowheads, positions, widths that change along the line, calligraphic, scattered, stretched and repeated shapes |
| Fills | Colors, gradients, patterns, gradient meshes |
| Repeats and blends | Around a point, in a grid, in steps, mirrored, blends between shapes |
| Bending | Zigzag, roughen, twist, pucker and bloat, warp, bend into another shape |
| Images | Turn a picture into shapes with 2 to 32 colors |

## Text

Text on one line, in a box or along a path. Size, weight, italics, spacing, line height, raising and paragraph settings can change for some of the letters. Text turns into shapes.

## Documents

Artboards, guides, rulers, a grid, snapping, a perspective grid, history, recorded steps that play on other files, and unsaved work that comes back after a crash.

On Linux only for now, the graphics card draws the document in the window when that is faster, such as with effects, blurs or many layers of pixels. The CPU draws the rest, and always what is saved or exported. `SUNSET_GPU=off` in the environment turns the card off.

## Files

| Kind | Opens | Writes |
| --- | --- | --- |
| Pictures | PNG, JPEG, WebP, GIF, BMP, TIFF, QOI, TGA, PPM, HEIC, AVIF | PNG, JPEG, WebP, GIF with animation, BMP, TIFF, QOI, TGA |
| Drawings | SVG, PDF | SVG, PDF |
| Layered | PSD, PSB | PSD, PSB |
| Presets | ABR, GRD, PAT, ASE, ACO, GPL, CUBE | ASE, ACO, GPL |

ABR, GRD, ASE, ACO and PAT presets were only tested with files that the tests make, so files from other apps may still surprise.

### What gets lost

- **PSD and PSB:** filters become part of the pixels, and artboards are written as empty groups.
- **PDF:** text is written as shapes. Embedded fonts, some picture kinds, mesh gradients and files with a password don't open.
- **SVG:** filters other than blur and shadow, and linked pictures, are left out.
- **Gradient meshes** become pixels in SVG, PDF and PSD.
- **TIFF** with JPEG inside doesn't open, and only the first picture of a GIF does.
- **ABR** brushes keep their tip, size, spacing, angle, roundness and hardness. **GRD** opens version 5 only.

## Not there yet

- **Color:** CMYK documents, spot colors, soft proofing, and 32-bit documents.
- **Photos:** camera RAW files, HDR merging, panoramas, and lining up or stacking photos.
- **Drawing:** pen pressure, symbols, live paint groups, charts, and shapes in 3D.
- **Text:** vertical text, columns and linked boxes, hyphenation, spell check, find and replace, text styles, font features and variable fonts.
- **Files:** EPS, and printing.
- **Automation:** scripts, plugins, and recorded steps that stay after closing the app. Steps drawn by hand, such as painting or liquify, aren't recorded.
- **Generative tools** and anything else that needs an online service.
- **Video, animation timelines, and slices for websites.**
- **Copying layers to other apps.** Copy and paste of layers works inside Sunset.
