@echo off
rem build.bat - mingw-w64 build driver for autorun.exe.
setlocal
rem MINGW_BIN may be preset; otherwise take gcc from PATH and fall back to the
rem usual installation folders.
if not defined MINGW_BIN (
  for /f "delims=" %%G in ('where gcc 2^>nul') do (
    if not defined MINGW_BIN set "MINGW_BIN=%%~dpG"
  )
)
if defined MINGW_BIN if "%MINGW_BIN:~-1%"=="\" set "MINGW_BIN=%MINGW_BIN:~0,-1%"
if not defined MINGW_BIN (
  if exist "C:\VSS\mingw64\bin\gcc.exe" set "MINGW_BIN=C:\VSS\mingw64\bin"
)
if not defined MINGW_BIN (
  if exist "E:\Apps\Dev\VSS\mingw64\bin\gcc.exe" set "MINGW_BIN=E:\Apps\Dev\VSS\mingw64\bin"
)
if not defined MINGW_BIN (
  echo ERROR: mingw-w64 not found. Set MINGW_BIN to the folder containing gcc.exe.
  exit /b 1
)
echo Using mingw-w64 in "%MINGW_BIN%"
set "CC=%MINGW_BIN%\gcc.exe"
set "WINDRES=%MINGW_BIN%\windres.exe"
set "CFLAGS=-std=c11 -Wall -Wextra -Werror -pedantic -O2 -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 -DWIN32_LEAN_AND_MEAN -I. -Ishell_config -Ishell_ui -Iarchive_engine -Ic_registry_module"
if not exist build mkdir build
%WINDRES% -I. -I shell_ui app.rc -O coff -o build\app.res || exit /b 1
%CC% %CFLAGS% -c shell_config\path_util.c       -o build\path_util.o       || exit /b 1
%CC% %CFLAGS% -c shell_config\ini_file.c        -o build\ini_file.o        || exit /b 1
%CC% %CFLAGS% -c shell_config\collection.c      -o build\collection.o      || exit /b 1
%CC% %CFLAGS% -c archive_engine\ae_util.c       -o build\ae_util.o         || exit /b 1
%CC% %CFLAGS% -c archive_engine\ae_embedded.c   -o build\ae_embedded.o     || exit /b 1
%CC% %CFLAGS% -c archive_engine\ae_rar.c        -o build\ae_rar.o          || exit /b 1
%CC% %CFLAGS% -c archive_engine\archive_engine.c -o build\archive_engine.o || exit /b 1
%CC% %CFLAGS% -c c_registry_module\win_reg_core.c    -o build\win_reg_core.o    || exit /b 1
%CC% %CFLAGS% -c c_registry_module\win_reg_parse.c   -o build\win_reg_parse.o   || exit /b 1
%CC% %CFLAGS% -c c_registry_module\win_reg_overlay.c -o build\win_reg_overlay.o || exit /b 1
%CC% %CFLAGS% -c c_registry_module\win_reg_elevate.c -o build\win_reg_elevate.o || exit /b 1
%CC% %CFLAGS% -c shell_ui\i18n.c                -o build\i18n.o            || exit /b 1
%CC% %CFLAGS% -c shell_ui\ui_image.c            -o build\ui_image.o        || exit /b 1
%CC% %CFLAGS% -c shell_ui\media.c               -o build\media.o           || exit /b 1
%CC% %CFLAGS% -c shell_ui\installer.c           -o build\installer.o       || exit /b 1
%CC% %CFLAGS% -c shell_ui\installer_reg.c       -o build\installer_reg.o   || exit /b 1
%CC% %CFLAGS% -c shell_ui\uninstall.c           -o build\uninstall.o       || exit /b 1
%CC% %CFLAGS% -c shell_ui\worker.c              -o build\worker.o          || exit /b 1
%CC% %CFLAGS% -c shell_ui\main_wnd.c            -o build\main_wnd.o        || exit /b 1
%CC% %CFLAGS% -c shell_ui\main.c                -o build\main.o            || exit /b 1
%CC% %CFLAGS% -mwindows -municode -o build\autorun.exe ^
      build\main.o build\main_wnd.o build\worker.o build\media.o ^
      build\ui_image.o build\i18n.o build\collection.o build\ini_file.o ^
      build\path_util.o build\installer.o build\installer_reg.o ^
      build\uninstall.o build\archive_engine.o build\ae_rar.o ^
      build\ae_embedded.o build\ae_util.o build\win_reg_core.o ^
      build\win_reg_parse.o build\win_reg_overlay.o build\win_reg_elevate.o ^
      build\app.res ^
      -lgdiplus -lcomctl32 -lshell32 -lole32 -luuid -lwinmm ^
      -ldwmapi -luxtheme -luser32 -lgdi32 -ladvapi32 || exit /b 1
if exist samples\autorun.ini copy /y samples\autorun.ini build\autorun.ini >nul
echo Built build\autorun.exe
exit /b 0
