@echo off
setlocal enabledelayedexpansion

if not exist x64\Debug mkdir x64\Debug

set SOURCES=
for /r src %%f in (*.cpp) do (
    set SOURCES=!SOURCES! "%%f"
)
for /r three-party %%f in (*.cpp) do (
    set SOURCES=!SOURCES! "%%f"
)

set INCLUDES=-Isrc -Ithree-party
for /d /r three-party %%d in (*) do (
    set INCLUDES=!INCLUDES! -I"%%d"
)

set LIB_DIRS=
for /d /r three-party %%d in (*) do (
    if exist "%%d\*.a" set LIB_DIRS=!LIB_DIRS! -L"%%d"
    if exist "%%d\*.lib" set LIB_DIRS=!LIB_DIRS! -L"%%d"
)

g++ -std=c++20 -O2 -Wall -Wextra -Werror ^
    %INCLUDES% ^
    %SOURCES% ^
    %LIB_DIRS% ^
    -lvulkan-1 -lglfw3 -lgdi32 -lopengl32 -ldwmapi ^
    -o x64\Debug\VkAtlas.exe

if %errorlevel% neq 0 (
    echo [HATA] Derleme basarisiz!
    exit /b %errorlevel%
)

echo [BASARILI] build\VkAtlas.exe olusturuldu.
