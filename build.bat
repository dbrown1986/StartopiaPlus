@echo off
setlocal

echo ========================================
echo   StartopiaPlus x86 Release Build Menu
echo ========================================
echo   [1] Visual Studio 2022 (MSVC x86)
echo   [2] Ninja + GCC (MSYS2 MinGW32)
echo   [3] Ninja + Clang (llvm-mingw x86)
echo   [Q] Quit
echo ========================================
choice /c 123Q /n /m "Select a toolchain: "

if errorlevel 4 exit /b 0
if errorlevel 3 (
    set "CFG=llvm-mingw-x86"
    set "BLD=llvm-mingw-x86-release"
    set "LOG=build_llvm_mingw.log"
    goto :build
)
if errorlevel 2 (
    set "CFG=ninja-release"
    set "BLD=ninja-release"
    set "LOG=build_ninja_gcc.log"
    goto :build
)
if errorlevel 1 (
    set "CFG=msvc-x86"
    set "BLD=msvc-x86-release"
    set "LOG=build_msvc.log"
    goto :build
)

:build
echo.
echo Logging build output to %LOG%...
powershell -NoProfile -Command "& { Write-Output '=== Configuring %CFG% ==='; cmake --preset %CFG% 2>&1; if ($LASTEXITCODE -ne 0) { Write-Output 'Configure failed!'; exit $LASTEXITCODE }; Write-Output ''; Write-Output '=== Building %BLD% ==='; cmake --build --preset %BLD% 2>&1 } | Tee-Object -FilePath '%LOG%'"
pause