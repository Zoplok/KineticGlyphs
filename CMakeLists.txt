cmake_minimum_required(VERSION 3.21)

if(APPLE AND NOT DEFINED CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "x86_64;arm64" CACHE STRING "macOS universal architectures")
endif()

project(KineticGlyphs VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# Locate Adobe After Effects SDK
# ---------------------------------------------------------------------------
if(NOT DEFINED AE_SDK_ROOT OR AE_SDK_ROOT STREQUAL "")
    if(DEFINED ENV{AE_SDK_ROOT} AND NOT "$ENV{AE_SDK_ROOT}" STREQUAL "")
        set(AE_SDK_ROOT "$ENV{AE_SDK_ROOT}" CACHE PATH "Path to the Adobe After Effects SDK root")
    else()
        set(AE_SDK_ROOT "" CACHE PATH "Path to the Adobe After Effects SDK root")
    endif()
endif()

if(AE_SDK_ROOT STREQUAL "")
    message(FATAL_ERROR
        "AE_SDK_ROOT is not set. Pass -DAE_SDK_ROOT=/path/to/AfterEffectsSDK "
        "or set the AE_SDK_ROOT environment variable.")
endif()

file(TO_CMAKE_PATH "${AE_SDK_ROOT}" AE_SDK_ROOT_NORM)

if(NOT EXISTS "${AE_SDK_ROOT_NORM}/Examples/Headers/AE_Effect.h")
    message(FATAL_ERROR
        "Invalid AE_SDK_ROOT ('${AE_SDK_ROOT_NORM}'): "
        "could not find Examples/Headers/AE_Effect.h.")
endif()

set(AE_HEADERS_DIR      "${AE_SDK_ROOT_NORM}/Examples/Headers")
set(AE_HEADERS_SP_DIR   "${AE_SDK_ROOT_NORM}/Examples/Headers/SP")
set(AE_HEADERS_WIN_DIR  "${AE_SDK_ROOT_NORM}/Examples/Headers/Win")
set(AE_UTIL_DIR         "${AE_SDK_ROOT_NORM}/Examples/Util")
set(AE_RESOURCES_DIR    "${AE_SDK_ROOT_NORM}/Examples/Resources")

# ---------------------------------------------------------------------------
# Sources
# ---------------------------------------------------------------------------
set(KG_COMMON_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/src/KineticGlyphs.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/KineticGlyphs.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/FontRenderer.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/FontRenderer.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/PlatformDialog.h"
)

set(PIPL_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/KineticGlyphsPiPL.r")

if(WIN32)
    list(APPEND KG_COMMON_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/src/PlatformDialog_Win.cpp"
    )

    set(PIPL_TOOL "${AE_RESOURCES_DIR}/PiPLTool.exe")
    if(NOT EXISTS "${PIPL_TOOL}")
        message(FATAL_ERROR "Could not locate PiPLTool.exe at '${PIPL_TOOL}'.")
    endif()

    set(PIPL_RR  "${CMAKE_CURRENT_BINARY_DIR}/KineticGlyphsPiPL.rr")
    set(PIPL_RRC "${CMAKE_CURRENT_BINARY_DIR}/KineticGlyphsPiPL.rrc")
    set(PIPL_RC  "${CMAKE_CURRENT_BINARY_DIR}/KineticGlyphsPiPL.rc")

    # 1. Preprocess .r -> .rr using MSVC cl.exe /EP
    add_custom_command(
        OUTPUT "${PIPL_RR}"
        COMMAND "${CMAKE_CXX_COMPILER}" /nologo
                /I "${AE_HEADERS_DIR}"
                /I "${AE_HEADERS_WIN_DIR}"
                /I "${AE_RESOURCES_DIR}"
                /I "${CMAKE_CURRENT_SOURCE_DIR}/src"
                /EP "${PIPL_SOURCE}" > "${PIPL_RR}"
        DEPENDS "${PIPL_SOURCE}"
        COMMENT "Preprocessing KineticGlyphsPiPL.r -> KineticGlyphsPiPL.rr"
    )

    # 2. Compile .rr -> .rrc using Adobe PiPLTool.exe
    add_custom_command(
        OUTPUT "${PIPL_RRC}"
        COMMAND "${PIPL_TOOL}" "${PIPL_RR}" "${PIPL_RRC}"
        DEPENDS "${PIPL_RR}"
        COMMENT "Compiling KineticGlyphsPiPL.rr -> KineticGlyphsPiPL.rrc"
    )

    # 3. Preprocess .rrc -> .rc with MSWindows defined
    add_custom_command(
        OUTPUT "${PIPL_RC}"
        COMMAND "${CMAKE_CXX_COMPILER}" /nologo /D "MSWindows" /EP "${PIPL_RRC}" > "${PIPL_RC}"
        DEPENDS "${PIPL_RRC}"
        COMMENT "Generating Windows resource script KineticGlyphsPiPL.rc"
    )

    list(APPEND KG_COMMON_SOURCES "${PIPL_RC}")

elseif(APPLE)
    enable_language(OBJCXX)

    list(APPEND KG_COMMON_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/src/PlatformDialog_Mac.mm"
    )

    set_source_files_properties(
        "${CMAKE_CURRENT_SOURCE_DIR}/src/PlatformDialog_Mac.mm"
        PROPERTIES COMPILE_FLAGS "-fobjc-arc"
    )

    find_program(REZ_TOOL Rez
        HINTS
            /usr/bin
            /Applications/Xcode.app/Contents/Developer/usr/bin
            /Library/Developer/CommandLineTools/usr/bin
    )
    if(NOT REZ_TOOL)
        message(FATAL_ERROR
            "Could not find Apple 'Rez' tool. Install Xcode or Xcode Command Line Tools.")
    endif()

    set(PIPL_RSRC "${CMAKE_CURRENT_BINARY_DIR}/KineticGlyphs.rsrc")

    add_custom_command(
        OUTPUT "${PIPL_RSRC}"
        COMMAND "${REZ_TOOL}"
                -o "${PIPL_RSRC}"
                -d AE_OS_MAC=1
                -i "${AE_HEADERS_DIR}"
                -i "${AE_RESOURCES_DIR}"
                -i "${CMAKE_CURRENT_SOURCE_DIR}/src"
                -useDF
                "${PIPL_SOURCE}"
        DEPENDS "${PIPL_SOURCE}"
        COMMENT "Compiling KineticGlyphsPiPL.r -> KineticGlyphs.rsrc"
        VERBATIM
    )

    add_custom_target(KineticGlyphs_PiPL DEPENDS "${PIPL_RSRC}")
else()
    message(FATAL_ERROR "Unsupported platform: KineticGlyphs supports Windows and macOS only.")
endif()

# ---------------------------------------------------------------------------
# Plugin Target
# ---------------------------------------------------------------------------
add_library(KineticGlyphs MODULE ${KG_COMMON_SOURCES})

target_include_directories(KineticGlyphs PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
    "${AE_HEADERS_DIR}"
    "${AE_HEADERS_SP_DIR}"
    "${AE_UTIL_DIR}"
    "${AE_RESOURCES_DIR}"
)

if(WIN32)
    target_include_directories(KineticGlyphs PRIVATE "${AE_HEADERS_WIN_DIR}")

    set_target_properties(KineticGlyphs PROPERTIES
        PREFIX ""
        SUFFIX ".aex"
        OUTPUT_NAME "KineticGlyphs"
    )

    target_compile_definitions(KineticGlyphs PRIVATE
        MSWindows=1
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _CRT_SECURE_NO_WARNINGS
        UNICODE
        _UNICODE
    )

    if(MSVC)
        target_compile_options(KineticGlyphs PRIVATE /W4 /permissive- /EHsc /utf-8 /MP)
    endif()

    target_link_libraries(KineticGlyphs PRIVATE
        comdlg32
        user32
        gdi32
    )

elseif(APPLE)
    add_dependencies(KineticGlyphs KineticGlyphs_PiPL)

    set_target_properties(KineticGlyphs PROPERTIES
        BUNDLE TRUE
        BUNDLE_EXTENSION "plugin"
        PREFIX ""
        SUFFIX ""
        OUTPUT_NAME "KineticGlyphs"
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN YES
        XCODE_ATTRIBUTE_WRAPPER_EXTENSION "plugin"
        MACOSX_BUNDLE_BUNDLE_NAME "KineticGlyphs"
        MACOSX_BUNDLE_EXECUTABLE_NAME "KineticGlyphs"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.kineticglyphs.aftereffects.KineticGlyphs"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    )

    target_compile_definitions(KineticGlyphs PRIVATE
        AE_OS_MAC=1
    )

    target_compile_options(KineticGlyphs PRIVATE -Wall -Wextra -Wno-unused-parameter)

    target_link_libraries(KineticGlyphs PRIVATE
        "-framework Cocoa"
        "-framework CoreFoundation"
        "-framework AppKit"
    )

    # Install PiPL .rsrc and PkgInfo ('eFX2FXTC') into the .plugin bundle
    add_custom_command(TARGET KineticGlyphs POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory
                "$<TARGET_BUNDLE_CONTENT_DIR:KineticGlyphs>/Resources"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${PIPL_RSRC}"
                "$<TARGET_BUNDLE_CONTENT_DIR:KineticGlyphs>/Resources/KineticGlyphs.rsrc"
        COMMAND /bin/sh -c "printf 'eFX2FXTC' > '$<TARGET_BUNDLE_CONTENT_DIR:KineticGlyphs>/PkgInfo'"
        COMMENT "Packaging PiPL resource and PkgInfo into KineticGlyphs.plugin"
    )
endif()
