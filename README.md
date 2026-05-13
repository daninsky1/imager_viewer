# Inkbreaker Image Viewer

C++20 desktop image viewer built as a test application for `inkbreaker-gui`.

## Features

- Opens one image file or a directory passed on the command line.
- Navigates previous/next through deterministic filename-sorted folders.
- Displays images centered and scaled to fit.
- Applies EXIF orientation before display.
- Supports zoom, fit-to-window, mouse-wheel zoom, and mouse panning when zoomed.
- Reads XMP MWG Regions face metadata with ExifTool when available.
- Reads `.xmp` sidecars directly before trying embedded XMP.
- Draws face rectangles and person labels over the image.
- Shows filename, dimensions, face count, and people list in the right sidebar.
- Keeps metadata reading behind `metadata::MwgXmpReader`.

Image decoding uses Imlib2, then converts decoded pixels into a Blend2D `BLImage` for rendering through `inkbreaker-gui`.

## Build

```bash
sudo apt install libimlib2-dev
sudo apt install libexif-dev
cmake -S image_viewer -B image_viewer/build
cmake --build image_viewer/build
ctest --test-dir image_viewer/build --output-on-failure
```

The CMake project links the local `../inkbreaker-gui` sources directly so the viewer remains an application of that GUI library. It does not depend on Qt, GTK, wxWidgets, or ImGui.

## Usage

```bash
./image_viewer/build/image_viewer /path/to/photo.jpg
./image_viewer/build/image_viewer /path/to/folder
```

Keyboard shortcuts:

- Right or `N`: next image
- Left or `P`: previous image
- `+`: zoom in
- `-`: zoom out
- `0`: fit to window
- `F`: toggle face overlay

The toolbar exposes the same actions and uses SDL3 native file/folder dialogs for opening images.

## MWG Regions Mapping

The companion `facerec` tool writes XMP MWG Regions as:

- `mwg-rs:Type`: only `Face` regions are displayed.
- `mwg-rs:Name`: person label.
- `mwg-rs:Area stArea:x/y/w/h`: normalized area.

MWG `stArea:x` and `stArea:y` are center coordinates, not top-left coordinates. The reader converts them to the viewer's top-left normalized `FaceRegion`:

```text
normalizedX = centerX - width / 2
normalizedY = centerY - height / 2
```

The canvas then maps normalized image rectangles to screen rectangles using the current fit scale, zoom multiplier, centered image offset, and pan offset.

Missing ExifTool, missing XMP, or invalid regions never block image display. Invalid regions are ignored.

EXIF orientation is read directly from JPEG APP1/TIFF metadata first, then through ExifTool as a fallback using argument-array subprocess execution. If no orientation tag can be read, the viewer falls back to orientation `1` and displays the decoded pixels as-is.
