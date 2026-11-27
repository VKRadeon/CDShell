/*
 * ui_image.h - GDI+ image wrapper used for covers and the splash screen.
 */

#ifndef CD_UI_IMAGE_H
#define CD_UI_IMAGE_H

#include "common.h"

#include <gdiplus.h>

typedef struct UiImage {
    GpImage *image;
    UINT width;
    UINT height;
} UiImage;

void ui_image_init(UiImage *img);
bool ui_image_load(UiImage *img, const wchar_t *path);
void ui_image_free(UiImage *img);
void ui_image_draw(HDC dc, const UiImage *img, int x, int y, int width,
                   int height);

#endif /* CD_UI_IMAGE_H */
