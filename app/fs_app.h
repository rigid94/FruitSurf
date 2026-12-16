// fs_app.h - the parts of app.c a test drives directly (the desktop SDK has no pad).
#pragma once
#include <stdint.h>
void fs_app_pad(uint16_t held, uint16_t pressed, double now);   // one pad sample, as app_tick reads it
void fs_app_pointer(int *x, int *y);                            // where the pointer is
int fs_app_video(double *clock);   // 0: no video is up, 1: it is loading (or failed), 2: it has started
int fs_app_frame(uint8_t *out);   // the last picture sent to the phone: 384 * 640 bytes of BC7 in slot order; 1 if any
