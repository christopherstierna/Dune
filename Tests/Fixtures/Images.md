# Image import fixtures

[RendererTest](../Renderer.cpp) and [FuzzImage](../FuzzImage.cpp) share these inputs. All pixel patterns were created for Dune and are covered by the [project license](../../LICENSE). The generation tools below are only needed to recreate the files.

The 2 × 2 reference pattern has white and red across the top row, green and blue across the bottom row. Each primary has one channel at 255 and the others at zero.

| File | Generation | Purpose |
| --- | --- | --- |
| [Alpha.png](Images/Alpha.png) | Netpbm 10.86.51 `pamtopng` on an 8-bit RGBA PAM of the pattern. Blue has alpha 128. Other pixels have alpha 255. | Straight alpha after decoding |
| [Alpha.qoi](Images/Alpha.qoi) | Hand-encoded the same RGBA pattern using three DIFF chunks and one RGBA chunk. | Wrapped channel differences and straight alpha |
| [Chunks.qoi](Images/Chunks.qoi) | Hand-encoded a 4 × 2 RGBA image with chunk bytes `00 ff 0a 14 1e 80 fe 00 00 ff 47 c1 a1 79 14`. | All six chunk types, an initially transparent index entry, a run across rows and a later reference to slot 20 |
| [Corners.bmp](Images/Corners.bmp) | Netpbm 10.86.51 `ppmtobmp -bpp=24` on an RGB PPM of the pattern. | Bottom-up BGR rows with two bytes of padding |
| [Frames.gif](Images/Frames.gif) | GIFLIB 6.1 `gifbuild` with a global white, red, green, blue palette. Frame one uses rows `01` and `23`. Frame two uses `32` and `10`. | First-frame selection |
| [Corners.tga](Images/Corners.tga) | Uncompressed 24-bit BGR, top origin, no color map, Truevision footer. | TGA orientation and channel order |
| [Corners.hdr](Images/Corners.hdr) | Radiance RGBE scanlines with exponent 129 and primary mantissas 128. | Unit primaries mapped to RGBA8 within three byte levels |
| [Alpha.webp](Images/Alpha.webp) | libwebp 1.6 `cwebp -lossless -exact` on the same pattern as Alpha.png. | Exact straight RGBA |
| [Frames.webp](Images/Frames.webp) | `img2webp -lossless -d 120` on the alpha pattern followed by its reverse. | First composited animation frame |
| [Progressive.jpg](Images/Progressive.jpg) | Same solid PPM as Solid.jpg, encoded with `cjpeg -quality 95 -progressive`. | Progressive scan decoding |
| [Solid.jpg](Images/Solid.jpg) | libjpeg-turbo 3.2.2 `cjpeg -optimize -quality 95` on a binary PPM with every pixel set to RGB (48, 112, 208). | Lossy decoding with a tolerance of three levels per RGB channel |

Both QOI inputs use the sRGB flag and the header and end marker from the [QOI 1.0 specification](https://qoiformat.org/qoi-specification.pdf). Keep the [seed directory](Images) read-only during [fuzzing](../../Documentation/Development/Verification.md#import-fuzzing). Store new mutations in the build tree.
