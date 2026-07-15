#define STB_IMAGE_IMPLEMENTATION
// Only PNG and JPEG are ever decoded (generated images, album captures, QR). Drop
// the other seven decoders (GIF/PSD/PIC/HDR/TGA/BMP/PNM) so untrusted network bytes
// can't reach their historically CVE-prone paths — stbi_load picks the decoder from
// the content's magic bytes, not the file extension.
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
// Cap decoded dimensions well under anything a 1280x720 handheld needs, so a tiny
// "decompression bomb" (e.g. a 16000x16000 header) can't force a ~1 GB allocation.
#define STBI_MAX_DIMENSIONS 8192
#include "stb_image.h"
