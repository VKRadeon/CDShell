/*
 * media.h - GDI+ splash screen and looping background music.
 */

#ifndef CD_MEDIA_H
#define CD_MEDIA_H

#include "common.h"

bool media_init(HINSTANCE instance);
void media_shutdown(void);

bool media_splash_show(HINSTANCE instance, const wchar_t *exe_dir,
                       const wchar_t *exe_name, int duration_ms);

/*
 * Splash picture of the collection: <ExeName>.png, Autorun.png, <ExeName>.jpg
 * or Autorun.jpg next to autorun.exe.  The splash window uses it, and the main
 * window shows it in place of the cover of a game that has no <BaseName>.jpg.
 */
bool media_splash_path(const wchar_t *exe_dir, const wchar_t *exe_name,
                       wchar_t *path, size_t cap);

bool media_music_open(const wchar_t *exe_dir, bool autoplay);
void media_music_close(void);
bool media_music_available(void);
bool media_music_toggle(void);
bool media_music_is_playing(void);
void media_music_service(void);
const wchar_t *media_music_path(void);

#endif /* CD_MEDIA_H */
