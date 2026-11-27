/*
 * ui_image.c - GDI+ loading and proportional drawing of pictures.
 */

#include "ui_image.h"

void ui_image_init(UiImage *img)
{
    if (img == NULL) {
        return;
    }
    img->image = NULL;
    img->width = 0;
    img->height = 0;
}

bool ui_image_load(UiImage *img, const wchar_t *path)
{
    GpImage *image = NULL;
    UINT width = 0;
    UINT height = 0;

    if (img == NULL || path == NULL || path[0] == L'\0') {
        return false;
    }
    if (GdipLoadImageFromFile(path, &image) != Ok || image == NULL) {
        return false;
    }
    if (GdipGetImageWidth(image, &width) != Ok ||
        GdipGetImageHeight(image, &height) != Ok || width == 0 || height == 0) {
        (void)GdipDisposeImage(image);
        return false;
    }
    ui_image_free(img);
    img->image = image;
    img->width = width;
    img->height = height;
    return true;
}

void ui_image_free(UiImage *img)
{
    if (img == NULL) {
        return;
    }
    if (img->image != NULL) {
        (void)GdipDisposeImage(img->image);
    }
    img->image = NULL;
    img->width = 0;
    img->height = 0;
}

void ui_image_draw(HDC dc, const UiImage *img, int x, int y, int width,
                   int height)
{
    GpGraphics *graphics = NULL;

    if (dc == NULL || img == NULL || img->image == NULL || width <= 0 ||
        height <= 0) {
        return;
    }
    if (GdipCreateFromHDC(dc, &graphics) != Ok || graphics == NULL) {
        return;
    }
    (void)GdipSetInterpolationMode(graphics, InterpolationModeHighQualityBicubic);
    (void)GdipDrawImageRectI(graphics, img->image, x, y, width, height);
    (void)GdipDeleteGraphics(graphics);
}
