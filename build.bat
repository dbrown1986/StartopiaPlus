@echo off
setlocal

echo ========================================
echo   StartopiaPlus x86 Release Build Menu
echo ========================================
echo   [1] Visual Studio 2022 (MSVC x86)
echo   [2] Ninja + GCC (MSYS2 MinGW32)
echo   [3] Ninja + Clang (llvm-mingw x86)
echo   [T] Test build all (run all three toolchains)
echo   [Q] Quit
echo ========================================
choice /c 123TQ /n /m "Select a toolchain: "

if errorlevel 5 exit /b 0
if errorlevel 4 goto :testall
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
call :fix_time
echo.
echo Logging build output to %LOG%...
powershell -NoProfile -Command "& { Write-Output '=== Configuring %CFG% ==='; cmake --preset %CFG% 2>&1; if ($LASTEXITCODE -ne 0) { Write-Output 'Configure failed!'; exit $LASTEXITCODE }; Write-Output ''; Write-Output '=== Building %BLD% ==='; cmake --build --preset %BLD% 2>&1 } | Tee-Object -FilePath '%LOG%'"
pause
exit /b 0

:testall
set "FAILED="
call :buildone msvc-x86 msvc-x86-release build_msvc.log "MSVC"
call :buildone ninja-release ninja-release build_ninja_gcc.log "Ninja-GCC"
call :buildone llvm-mingw-x86 llvm-mingw-x86-release build_llvm_mingw.log "Ninja-Clang"
echo.
echo ========================================
if defined FAILED (
    echo   Test build all: FAILED -%FAILED%
) else (
    echo   Test build all: all three toolchains built OK
)
echo ========================================
pause
exit /b 0

:fix_time
rem Files with a timestamp in the future make Ninja re-run CMake forever
rem ("manifest 'build.ninja' still dirty after 100 tries"). Reset such files.
powershell -NoProfile -Command "$now = Get-Date; Get-ChildItem -LiteralPath '.' -Recurse -File -ErrorAction SilentlyContinue | Where-Object { $_.FullName -notmatch '\\build\\' -and $_.LastWriteTime -gt $now } | ForEach-Object { $_.LastWriteTime = $now }"
exit /b 0

:buildone
set "CFG=%~1"
set "BLD=%~2"
set "LOG=%~3"
set "NAME=%~4"
call :fix_time
echo.
echo ----------------------------------------
echo Testing %NAME% (%CFG%)
echo Logging build output to %LOG%...
powershell -NoProfile -Command "$ok = $true; Write-Output '=== Configuring %CFG% ==='; cmake --preset %CFG% 2>&1 | Tee-Object -FilePath '%LOG%'; if ($LASTEXITCODE -ne 0) { Write-Output 'Configure failed!'; $ok = $false } else { Write-Output ''; Write-Output '=== Building %BLD% ==='; cmake --build --preset %BLD% 2>&1 | Tee-Object -FilePath '%LOG%' -Append; if ($LASTEXITCODE -ne 0) { Write-Output 'Build failed!'; $ok = $false } }; if ($ok) { exit 0 } else { exit 1 }"
if errorlevel 1 set "FAILED=%FAILED% %NAME%"
exit /b 0
