cmake_minimum_required(VERSION 3.20)

# 1. Force 32-bit Win32 platform for Visual Studio generators
if(NOT DEFINED CMAKE_GENERATOR_PLATFORM AND WIN32)
    set(CMAKE_GENERATOR_PLATFORM "Win32" CACHE STRING "Platform" FORCE)
endif()

# 2. If using Ninja/Makefiles and no compiler was specified, prefer 32-bit MinGW if installed
if(WIN32 AND NOT CMAKE_GENERATOR MATCHES "Visual Studio" AND NOT CMAKE_C_COMPILER AND NOT CMAKE_CXX_COMPILER)
    # First check standard install paths
    find_program(MINGW32_GCC NAMES i686-w64-mingw32-gcc gcc
        PATHS "C:/msys64/mingw32/bin" "C:/llvm-mingw/bin" NO_DEFAULT_PATH)
    find_program(MINGW32_GXX NAMES i686-w64-mingw32-g++ g++
        PATHS "C:/msys64/mingw32/bin" "C:/llvm-mingw/bin" NO_DEFAULT_PATH)

    # Fallback: search PATH for an explicitly 32-bit prefixed compiler if not in standard locations
    if(NOT MINGW32_GCC OR NOT MINGW32_GXX)
        find_program(MINGW32_GCC NAMES i686-w64-mingw32-gcc)
        find_program(MINGW32_GXX NAMES i686-w64-mingw32-g++)
    endif()

    if(MINGW32_GCC AND MINGW32_GXX)
        get_filename_component(MINGW32_BIN_DIR "${MINGW32_GCC}" DIRECTORY)
        find_program(MINGW32_WINDRES NAMES windres i686-w64-mingw32-windres
            PATHS "${MINGW32_BIN_DIR}" NO_DEFAULT_PATH)

        set(CMAKE_C_COMPILER   "${MINGW32_GCC}" CACHE FILEPATH "C compiler" FORCE)
        set(CMAKE_CXX_COMPILER "${MINGW32_GXX}" CACHE FILEPATH "C++ compiler" FORCE)
        if(MINGW32_WINDRES)
            set(CMAKE_RC_COMPILER "${MINGW32_WINDRES}" CACHE FILEPATH "RC compiler" FORCE)
        endif()
    endif()
endif()

project(StartopiaPlus LANGUAGES C CXX RC)

# Statically link the MSVC runtime (/MT) into all EXEs and DLLs
# so they don't require the external VC++ Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")

# Force Release-only configurations on multi-config generators (Visual Studio)
if(CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_CONFIGURATION_TYPES "Release" CACHE STRING "Build configuration types" FORCE)
endif()

if(MINGW)
    set(CMAKE_RC_COMPILE_OBJECT "<CMAKE_RC_COMPILER> -O coff <DEFINES> <INCLUDES> <FLAGS> -i <SOURCE> -o <OBJECT>")
endif()

# Default to Release for single-config generators (Ninja, Make) if not set
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Choose the type of build." FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS "Release")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

# Enforce 32-bit x86 target (the game and hooks are 32-bit)
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR
        "StartopiaPlus is strictly 32-bit (x86/Win32), but CMake detected a 64-bit compiler.\n"
        "  - Visual Studio: configure with -A Win32 (or set Optional platform to Win32 in cmake-gui).\n"
        "  - MSYS2 MinGW: open cmake-gui / terminal from the 'MSYS2 MinGW 32-bit' shell.\n"
        "  - llvm-mingw / Clang: use the i686-w64-mingw32 compilers or pass a 32-bit toolchain file."
    )
endif()

# Shared output folders matching your .vcxproj layout
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>")
set(PLUGINS_OUTPUT_DIR "${CMAKE_BINARY_DIR}/$<CONFIG>/plugins")

# Keep final EXEs/DLLs clean by routing .lib and .exp files to a separate folder
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/lib")

# Helper function for compiler warnings and standard definitions
function(configure_startopia_target target_name)
    target_compile_definitions(${target_name} PRIVATE
        WIN32
        UNICODE
        _UNICODE
        $<$<CONFIG:Debug>:_DEBUG>
        $<$<CONFIG:Release>:NDEBUG>
    )
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W3 /sdl /permissive- /FI"${CMAKE_SOURCE_DIR}/Shared/mingw_compat.h")
        target_link_options(${target_name} PRIVATE /DEBUG:NONE)
    else()
        target_compile_options(${target_name} PRIVATE -Wall -include "${CMAKE_SOURCE_DIR}/Shared/mingw_compat.h")
    endif()
endfunction()

# Helper function for plugin DLLs
function(add_startopia_plugin target_name export_macro)
    add_library(${target_name} SHARED ${ARGN})
    configure_startopia_target(${target_name})
    target_compile_definitions(${target_name} PRIVATE
        ${export_macro}
        _WINDOWS
        _USRDLL
    )
    target_include_directories(${target_name} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/Shared"
    )
    set_target_properties(${target_name} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${PLUGINS_OUTPUT_DIR}"
        PREFIX "" # Ensures MinGW doesn't prepend "lib" to plugin DLL names
    )
    if(MSVC)
        target_compile_options(${target_name} PRIVATE
            $<$<CONFIG:Release>:/Gy /Oi>
        )
    else()
        target_compile_options(${target_name} PRIVATE
            $<$<CONFIG:Release>:-ffunction-sections>
        )
        target_link_options(${target_name} PRIVATE
            $<$<CONFIG:Release>:-static-libgcc -static-libstdc++>
        )
    endif()
endfunction()

# ==============================================================================
# Shared Static Libraries (Compiled once, reused by plugins)
# ==============================================================================

add_library(minhook STATIC
    Shared/buffer.c
    Shared/hde32.c
    Shared/hook.c
    Shared/trampoline.c
)
target_include_directories(minhook PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Shared")
configure_startopia_target(minhook)

add_library(imgui_dx11 STATIC
    Shared/imgui.cpp
    Shared/imgui_draw.cpp
    Shared/imgui_impl_dx11.cpp
    Shared/imgui_impl_win32.cpp
    Shared/imgui_tables.cpp
    Shared/imgui_widgets.cpp
)
target_include_directories(imgui_dx11 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Shared")
configure_startopia_target(imgui_dx11)

# ==============================================================================
# Core: StartopiaPlusPatcher
# ==============================================================================

set(PATCHER_MAIN_SOURCES
    StartopiaPlusPatcher.cpp
    Shared/PatcherCore.cpp
)

set(PATCHER_PAYLOAD_SOURCES
    Shared/payloads/Payload_1_00.cpp
    Shared/payloads/Payload_1_01.cpp
    Shared/payloads/Payload_1_01_1_b3.cpp
    Shared/payloads/Payload_1_01_1_b3_debug.cpp
    Shared/payloads/Payload_1_02.cpp
    Shared/versions/1.00.cpp
    Shared/versions/1.01.cpp
    Shared/versions/1.01.1-b3.cpp
    Shared/versions/1.01.1-b3_debug.cpp
    Shared/versions/1.02.cpp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/startopia_plus.ico")
    if(MINGW)
        set(PATCHER_RES_OBJ "${CMAKE_CURRENT_BINARY_DIR}/StartopiaPlusPatcher.rc.obj")
        add_custom_command(
            OUTPUT "${PATCHER_RES_OBJ}"
            COMMAND "${CMAKE_RC_COMPILER}" -O coff
                --include-dir="${CMAKE_CURRENT_SOURCE_DIR}"
                -i "${CMAKE_CURRENT_SOURCE_DIR}/StartopiaPlusPatcher.rc"
                -o "${PATCHER_RES_OBJ}"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/StartopiaPlusPatcher.rc"
                    "${CMAKE_CURRENT_SOURCE_DIR}/startopia_plus.ico"
        )
        list(APPEND PATCHER_MAIN_SOURCES "${PATCHER_RES_OBJ}")
    else()
        list(APPEND PATCHER_MAIN_SOURCES StartopiaPlusPatcher.rc)
    endif()
endif()

add_executable(StartopiaPlusPatcher WIN32
    ${PATCHER_MAIN_SOURCES}
    ${PATCHER_PAYLOAD_SOURCES}
)
configure_startopia_target(StartopiaPlusPatcher)
target_include_directories(StartopiaPlusPatcher PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Shared")
target_link_libraries(StartopiaPlusPatcher PRIVATE comctl32 comdlg32)

if(MSVC)
    target_compile_options(StartopiaPlusPatcher PRIVATE
        /GS-
        $<$<CONFIG:Release>:/Od /Gy /Oi>
    )
    # Payloads MUST be optimized in every config to fit in the 8 KB .mod section
    set_source_files_properties(${PATCHER_PAYLOAD_SOURCES} PROPERTIES
        COMPILE_OPTIONS "/O2;/GS-;/Gy"
    )
else()
    target_compile_options(StartopiaPlusPatcher PRIVATE
        -fno-stack-protector
        $<$<CONFIG:Release>:-O0 -ffunction-sections>
    )
    target_link_options(StartopiaPlusPatcher PRIVATE
        -municode
        $<$<CONFIG:Release>:-static>
    )
    set_source_files_properties(${PATCHER_PAYLOAD_SOURCES} PROPERTIES
        COMPILE_OPTIONS "-O2;-fno-stack-protector;-ffunction-sections"
    )
endif()

# ==============================================================================
# Core: StartopiaPluginsLoader
# ==============================================================================

add_library(StartopiaPluginsLoader SHARED
    StartopiaPluginsLoader/StartopiaPluginsLoaderDLLMain.cpp
)
configure_startopia_target(StartopiaPluginsLoader)
target_compile_definitions(StartopiaPluginsLoader PRIVATE
    STARTOPIAPLUGINSLOADER_EXPORTS
    _WINDOWS
    _USRDLL
)
target_include_directories(StartopiaPluginsLoader PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Shared")
set_target_properties(StartopiaPluginsLoader PROPERTIES PREFIX "")
if(NOT MSVC)
    target_link_options(StartopiaPluginsLoader PRIVATE
        $<$<CONFIG:Release>:-static-libgcc -static-libstdc++>
    )
endif()
# Note: Your Debug config references winmm.def if present:
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/StartopiaPluginsLoader/winmm.def")
    target_sources(StartopiaPluginsLoader PRIVATE StartopiaPluginsLoader/winmm.def)
endif()

# ==============================================================================
# Plugins (Output to <build>/<Config>/plugins/)
# ==============================================================================

add_startopia_plugin(CheeseburgerMenu CHEESEBURGERMENU_EXPORTS
    StartopiaPluginsLoader/CheeseburgerMenu/CheeseburgerMenuDLLMain.cpp
)
target_link_libraries(CheeseburgerMenu PRIVATE
    minhook imgui_dx11 d3d11 d3dcompiler dxgi dwmapi comctl32 psapi
)

add_startopia_plugin(QuickSandbox QUICKSANDBOX_EXPORTS
    StartopiaPluginsLoader/QuickSandbox/QuickSandboxDLLMain.cpp
)
target_link_libraries(QuickSandbox PRIVATE minhook)

add_startopia_plugin(StartopiaDisplay STARTOPIADISPLAY_EXPORTS
    StartopiaPluginsLoader/StartopiaDisplay/StartopiaDisplayDLLMain.cpp
)
target_link_libraries(StartopiaDisplay PRIVATE minhook dwmapi psapi)

add_startopia_plugin(StartopiaGraphics STARTOPIAGRAPHICS_EXPORTS
    StartopiaPluginsLoader/StartopiaGraphics/StartopiaGraphicsDLLMain.cpp
    StartopiaPluginsLoader/StartopiaGraphics/LooseImageConverter.cpp
    StartopiaPluginsLoader/StartopiaGraphics/LooseImageConverter.h
    StartopiaPluginsLoader/StartopiaGraphics/stb_image.h
    StartopiaPluginsLoader/StartopiaGraphics/stb_dxt.h
)
target_link_libraries(StartopiaGraphics PRIVATE minhook)

add_startopia_plugin(StartopiaHUD STARTOPIAHUD_EXPORTS
    StartopiaPluginsLoader/StartopiaHUD/StartopiaHUDDLLMain.cpp
)
target_link_libraries(StartopiaHUD PRIVATE minhook)

add_startopia_plugin(StartopiaMusic STARTOPIAAUDIO_EXPORTS
    StartopiaPluginsLoader/StartopiaMusic/StartopiaMusicDLLMain.cpp
    Shared/stb_vorbis.c
)
target_link_libraries(StartopiaMusic PRIVATE minhook winmm dsound)

add_startopia_plugin(GameplayTweaks GAMEPLAYTWEAKS_EXPORTS
    StartopiaPluginsLoader/GameplayTweaks/GameplayTweaksDLLMain.cpp
)
target_link_libraries(GameplayTweaks PRIVATE
    minhook imgui_dx11 d3d11 d3dcompiler dxgi dwmapi comctl32 psapi
)

# ==============================================================================
# Utilities: WAVtoTFA (Output to <build>/<Config>/tools/)
# ==============================================================================

set(WAVTOTFA_SOURCES
    WAVtoTFA/TfaConverter.cpp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/WAVtoTFA/WAVtoTFA.rc")
    if(MINGW)
        set(WAVTOTFA_RES_OBJ "${CMAKE_CURRENT_BINARY_DIR}/WAVtoTFA.rc.obj")
        add_custom_command(
            OUTPUT "${WAVTOTFA_RES_OBJ}"
            COMMAND "${CMAKE_RC_COMPILER}" -O coff
                --include-dir="${CMAKE_CURRENT_SOURCE_DIR}/WAVtoTFA"
                -i "${CMAKE_CURRENT_SOURCE_DIR}/WAVtoTFA/WAVtoTFA.rc"
                -o "${WAVTOTFA_RES_OBJ}"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/WAVtoTFA/WAVtoTFA.rc"
                    "${CMAKE_CURRENT_SOURCE_DIR}/WAVtoTFA/app.ico"
        )
        list(APPEND WAVTOTFA_SOURCES "${WAVTOTFA_RES_OBJ}")
    else()
        list(APPEND WAVTOTFA_SOURCES WAVtoTFA/WAVtoTFA.rc)
    endif()
endif()

add_executable(WAVtoTFA ${WAVTOTFA_SOURCES})
configure_startopia_target(WAVtoTFA)
target_compile_definitions(WAVtoTFA PRIVATE _CONSOLE)

set_target_properties(WAVtoTFA PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>/tools"
    # Debug uses Console subsystem; Release uses Windows subsystem (no console popup)
    WIN32_EXECUTABLE $<$<CONFIG:Release>:TRUE>
)

if(MSVC)
    target_compile_options(WAVtoTFA PRIVATE
        $<$<CONFIG:Release>:/Gy /Oi>
    )
    # Match <RuntimeLibrary>MultiThreaded</RuntimeLibrary> in Release
    set_property(TARGET WAVtoTFA PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:DebugDLL>"
    )
    target_link_options(WAVtoTFA PRIVATE
        $<$<CONFIG:Release>:/VERSION:1.00>
    )
else()
    target_compile_options(WAVtoTFA PRIVATE
        $<$<CONFIG:Release>:-ffunction-sections>
    )
    target_link_options(WAVtoTFA PRIVATE
        $<$<CONFIG:Release>:-static-libgcc -static-libstdc++>
    )
endif()

# ==============================================================================
# Utilities: DDSConv (Output to <build>/<Config>/tools/)
# ==============================================================================

set(DDSCONV_SOURCES
    DDSConv/DDSConvCore.cpp
    DDSConv/DDSConvCore.h
    DDSConv/DDSConvGui.cpp
    DDSConv/stb_image.h
    DDSConv/stb_image_write.h
    DDSConv/stb_dxt.h
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/DDSConv/DDSConv.rc")
    if(MINGW)
        set(DDSCONV_RES_OBJ "${CMAKE_CURRENT_BINARY_DIR}/DDSConv.rc.obj")
        add_custom_command(
            OUTPUT "${DDSCONV_RES_OBJ}"
            COMMAND "${CMAKE_RC_COMPILER}" -O coff
                --include-dir="${CMAKE_CURRENT_SOURCE_DIR}/DDSConv"
                -i "${CMAKE_CURRENT_SOURCE_DIR}/DDSConv/DDSConv.rc"
                -o "${DDSCONV_RES_OBJ}"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/DDSConv/DDSConv.rc"
                    "${CMAKE_CURRENT_SOURCE_DIR}/DDSConv/app.ico"
        )
        list(APPEND DDSCONV_SOURCES "${DDSCONV_RES_OBJ}")
    else()
        list(APPEND DDSCONV_SOURCES DDSConv/DDSConv.rc)
    endif()
endif()

add_executable(DDSConv WIN32 ${DDSCONV_SOURCES})
configure_startopia_target(DDSConv)
target_include_directories(DDSConv PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/DDSConv")
target_link_libraries(DDSConv PRIVATE comdlg32 shell32 ole32 comctl32 gdi32 user32)

set_target_properties(DDSConv PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>/tools"
    WIN32_EXECUTABLE TRUE
)

if(MSVC)
    target_compile_options(DDSConv PRIVATE
        $<$<CONFIG:Release>:/Gy /Oi>
    )
    target_link_options(DDSConv PRIVATE
        $<$<CONFIG:Release>:/VERSION:1.2>
    )
else()
    target_compile_options(DDSConv PRIVATE
        $<$<CONFIG:Release>:-ffunction-sections>
    )
    target_link_options(DDSConv PRIVATE
        -mwindows
        $<$<CONFIG:Release>:-static-libgcc -static-libstdc++>
    )
endif()