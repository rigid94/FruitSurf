// fs_bc7.h - a square piece of the browser's picture as the phone's textures want it: BC7 mode 6 blocks in the
// texture's tiled order (the layout of FruitBasket's sdk/layout/phonekit/picture.py). The block packer is FruitTube's.
#pragma once
#include <stdint.h>
// bgrx: side x side pixels (side 128 or 256), 4 bytes each in B, G, R, x order, rows `stride` bytes apart.
// out: side * side bytes.
void fs_bc7_pack(const uint8_t *bgrx, int stride, int side, uint8_t *out);
// Back to pixels (tests): rgb is side x side x 3.
void fs_bc7_unpack(const uint8_t *in, int side, uint8_t *rgb);
