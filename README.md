# SubImage Maker

> This tool was written by **Claude Opus 5.5** (Anthropic).

![SubImage Maker](docs/screenshot.png)

A texture atlas tool for Metin2 UI. It packs multiple images into a single DDS file, lets you rearrange the pieces by dragging them, and writes a `.sub` file for every piece. It is fully standalone and does not depend on the client source.

## Building

Open `SubImageMaker.sln` with Visual Studio 2019/2022 (v142 toolset, C++17), select `Release | x64` (or x86) and build. Output: `bin\<platform>\Release\SubImageMaker.exe`. It links the static CRT, so the single exe can be copied anywhere.

Everything it needs is in the folder: Dear ImGui 1.91.5 (`third_party/imgui`, Win32 + DX11 backends), stb_image, stb_image_write and stb_dxt (`third_party/stb`).

## Language

The UI starts in English. Switch to Turkish from the **Language** menu. The choice is stored in `%APPDATA%\SubImageMaker\settings.ini`. When adding new UI text, use `Tr("English", "Türkçe")`.

## Usage

1. Drag and drop images onto the window, or use **Add images** (PNG, TGA, BMP, JPG, DDS).
2. **Auto pack** arranges the pieces with MaxRects. With "Auto size" on, it picks the smallest power-of-two size that fits. Locked pieces stay where they are.
3. Drag a piece on the canvas to move it. Moves snap to the grid in grid-sized steps, relative to the piece's position (hold Alt to disable snapping). A plain click only selects; nothing moves until you drag. Overlapping or out-of-bounds pieces are shown in red.
4. **Export** writes `<DDS name>.dds` and one `<piece name>.sub` per piece.

```
title subImage
version 2.0
image "atlas.dds"
left 192
top 0
right 224
bottom 32
```

The `image` value is "Path prefix" + "DDS name" + `.dds`.

### .sub version 1.0 vs 2.0

The client (`EterLib/GrpSubImage.cpp`) resolves the two versions differently:

- **2.0** (default): the `image` path is appended to **the folder the .sub file is in**. If the DDS sits next to the .sub files, leave the prefix empty (`image "atlas.dds"`). Do not put a full path like `d:/ymir work/...` here.
- **1.0**: the `image` path is appended to the fixed folder **`D:/Ymir Work/UI/`**. For example, with the prefix `dragonsoul/` the client opens `d:/ymir work/ui/dragonsoul/atlas.dds`, wherever the .sub file is.

Pick the version with ".sub version" in the right panel. The path the client will open is shown below it. When importing, the version is read from the .sub files.

### DDS format

Matches the client's reader (`EterImageLib/DXTCImage.cpp`): DXT1/DXT3/DXT5, `DDSD_LINEARSIZE`, no mipmaps, a single level. DXT1 has no alpha, so use DXT5 if any piece is transparent. "DXT preview" shows the compressed result on the canvas.

### Editing an existing atlas

**Import DDS + .sub**: pick a DDS, and every `.sub` in the same folder that points to it is opened as a piece. Move pieces, add new ones and export again. To add new pieces without changing the coordinates of existing ones, use **Edit > Lock all** first, then **Auto pack**.

### Project file

**Save** writes a `.json` project (atlas settings, piece names, source image paths, coordinates). Pieces without a source file (imported from a DDS) are saved as PNGs in `<project>_parts/`. Dropping a `.json` onto the window opens it.

## Shortcuts

| Key | Action |
|---|---|
| Mouse wheel | zoom |
| Right / middle button, Space + left button | pan |
| Arrows / Shift + Arrows | move 1 / 10 px |
| Del | delete selected piece |
| F | fit to screen |
| Ctrl+Z / Ctrl+Y | undo / redo |
| Ctrl+S, Ctrl+Shift+S, Ctrl+O, Ctrl+N | save, save as, open, new |
| Ctrl+E | export |

---

## Credits

- Written by **Claude Opus 5.5** (Anthropic).
- [Dear ImGui](https://github.com/ocornut/imgui) (MIT), [stb](https://github.com/nothings/stb) (MIT / Public Domain)
