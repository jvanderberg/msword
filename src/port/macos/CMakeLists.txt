cmake_minimum_required(VERSION 3.25)

set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "")
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "")

project(MicrosoftWordMacPort C CXX OBJC)

# Standalone project for the macOS port. Configure with:
#   cmake -S src/port/macos -B build/macos
#   cmake --build build/macos
# The Opus engine targets are added here incrementally as the port
# progresses; word_stub exists to validate the harness pipeline.

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(SDL2 REQUIRED CONFIG)

# macOS has no PE resource section. Embed the one RT_BITMAP consumed by the
# optional Word 95 toolbar so LoadImage(201, IMAGE_BITMAP) can return the real
# repository asset instead of forcing its synthetic fallback.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../assets/word95-toolbar.bmp"
    WORD95_TOOLBAR_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," WORD95_TOOLBAR_BYTES
    "${WORD95_TOOLBAR_HEX}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/wb_word95_toolbar.h"
    "static const unsigned char wb_word95_toolbar_bmp[] = {${WORD95_TOOLBAR_BYTES}};\n"
    "static const unsigned long wb_word95_toolbar_bmp_size = sizeof(wb_word95_toolbar_bmp);\n")

add_library(word_driver STATIC driver/word_driver.c)
target_include_directories(word_driver PUBLIC driver)

# ---- SDL2 backend (real Win32 implementations, strong symbols) ----------
find_package(SDL2_ttf CONFIG QUIET)
if(NOT TARGET SDL2_ttf::SDL2_ttf)
    find_library(SDL2_TTF_LIBRARY NAMES SDL2_ttf sdl2_ttf REQUIRED)
    find_path(SDL2_TTF_INCLUDE_DIR NAMES SDL_ttf.h PATH_SUFFIXES SDL2 REQUIRED)
    add_library(SDL2_ttf::SDL2_ttf UNKNOWN IMPORTED)
    set_target_properties(SDL2_ttf::SDL2_ttf PROPERTIES
        IMPORTED_LOCATION "${SDL2_TTF_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${SDL2_TTF_INCLUDE_DIR}")
endif()

add_library(word_backend STATIC
    backend/wb_window.c
    backend/wb_help.c
    backend/wb_message.c
    backend/wb_gdi.c
    backend/wb_text.c
    backend/wb_input.c
    backend/wb_menu.c
    backend/wb_native_menu.m
    backend/wb_fonts.m
    backend/wb_clipboard.m
    backend/wb_print.m
    backend/wb_print_escape.c
    backend/wb_lowmem.c
    backend/wb_user2.c
    backend/wb_hooks.c
    backend/wb_controls.c
    backend/wb_dialog.c
    backend/wb_commdlg.c
    backend/wb_spell.m
)
target_include_directories(word_backend PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/win32shim/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/driver"
    "${CMAKE_CURRENT_BINARY_DIR}"
)
target_link_libraries(word_backend PUBLIC word_driver SDL2::SDL2
    SDL2_ttf::SDL2_ttf "-framework AppKit" "-framework CoreText")
set_source_files_properties(backend/wb_native_menu.m PROPERTIES
    COMPILE_FLAGS "-fobjc-arc")
set_source_files_properties(backend/wb_fonts.m PROPERTIES
    COMPILE_FLAGS "-fobjc-arc")
set_source_files_properties(backend/wb_clipboard.m PROPERTIES
    COMPILE_FLAGS "-fobjc-arc")
set_source_files_properties(backend/wb_print.m PROPERTIES
    COMPILE_FLAGS "-fobjc-arc")
set_source_files_properties(backend/wb_spell.m PROPERTIES
    COMPILE_FLAGS "-fobjc-arc")
set_property(TARGET word_backend PROPERTY C_STANDARD 11)

add_executable(word_backend_selftest backend/wb_selftest.c)
target_link_libraries(word_backend_selftest PRIVATE word_backend
    word_backend_stubs word_driver)

add_executable(word_stub stub/stub_main.c)
target_link_libraries(word_stub PRIVATE word_driver SDL2::SDL2)

# ---- Opus engine ---------------------------------------------------------
# Mirrors the opus_original_engine target in ../../CMakeLists.txt (source
# list, per-file COMPILE_DEFINITIONS, .C-as-C overrides), compiled with the
# win32 shim. Generated inputs come from genresources.sh.

set(MSWORD_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../..")
set(OPUS_GEN_DIR "${MSWORD_ROOT}/build/macos/generated/original")

# Byte-level guard for the historical packed document header. Keep this
# independent of the engine archive so it tests the codec without unrelated
# runtime globals.
add_executable(opus_doc_codec_test
    "${MSWORD_ROOT}/src/port/original/opus_doc_codec.c"
    "${MSWORD_ROOT}/src/port/original/opus_doc_codec_test.c")
target_include_directories(opus_doc_codec_test PRIVATE
    "${OPUS_GEN_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/win32shim/include"
    "${MSWORD_ROOT}/src/port/original"
    "${MSWORD_ROOT}/src/Opus/wordtech"
    "${MSWORD_ROOT}/src/Opus/lib"
    "${MSWORD_ROOT}/src/Opus/dlg"
    "${MSWORD_ROOT}/src/Opus/resource"
    "${MSWORD_ROOT}/src/Opus")
target_compile_definitions(opus_doc_codec_test PRIVATE
    WIN WIN23 CRLF NONATIVE OPUS_X64 OPUS_MACOS NOMINMAX
    OPUS_README_DOC_PATH="${MSWORD_ROOT}/src/OpusProg/README.DOC"
    OPUS_FLDTYPES_DOC_PATH="${MSWORD_ROOT}/src/OpusEtAl/cashmere/doc/fldtypes.doc"
    OPUS_SRCHTEST_DOC_PATH="${MSWORD_ROOT}/src/OpusEtAl/cashmere/doc/srchtest.doc"
    OPUS_MATHDEMO_DOC_PATH="${MSWORD_ROOT}/src/OpusEtAl/cashmere/doc/mathdemo.doc")
target_compile_options(opus_doc_codec_test PRIVATE
    -funsigned-char -fms-extensions -w -std=gnu89)

# The full modern-format module depends on Windows OPC/COM, but its path
# classifier is platform-neutral and is used by the shared SDM runtime.
add_executable(opus_modern_path_test
    "${MSWORD_ROOT}/src/port/original/opus_modern_path.cpp"
    "${MSWORD_ROOT}/src/port/original/opus_modern_path_test.cpp")
target_compile_features(opus_modern_path_test PRIVATE cxx_std_17)

add_executable(opus_markdown_test
    "${MSWORD_ROOT}/src/port/original/opus_markdown.cpp"
    "${MSWORD_ROOT}/src/port/original/opus_markdown_test.cpp")
target_include_directories(opus_markdown_test PRIVATE
    "${MSWORD_ROOT}/src/port/original")
target_compile_features(opus_markdown_test PRIVATE cxx_std_17)

include(opus_engine_sources.cmake)

# Engine sources present in the Windows opus_original_engine target but not
# yet in the generated opus_engine_sources.cmake list. Their LANGUAGE C
# overrides already exist in that file; only the source entries were missing.
list(APPEND OPUS_ENGINE_SOURCES
    "${MSWORD_ROOT}/src/Opus/CLIPBORD.C"
    "${MSWORD_ROOT}/src/Opus/CLIPBRD2.C"
    "${MSWORD_ROOT}/src/Opus/CREATE2.C"
    "${MSWORD_ROOT}/src/Opus/DDESRVR.C"
    "${MSWORD_ROOT}/src/Opus/DLBENUM.C"
    "${MSWORD_ROOT}/src/Opus/EDIT.C"
    "${MSWORD_ROOT}/src/Opus/FIELDCMD.C"
    "${MSWORD_ROOT}/src/Opus/FILE2.C"
    "${MSWORD_ROOT}/src/Opus/GRSPEC.C"
    "${MSWORD_ROOT}/src/Opus/LOADFONT.C"
    "${MSWORD_ROOT}/src/Opus/PIC2.C"
    "${MSWORD_ROOT}/src/Opus/RTFIN.C"
    "${MSWORD_ROOT}/src/Opus/RTFOUT.C"
    "${MSWORD_ROOT}/src/Opus/RTFRARE.C"
    "${MSWORD_ROOT}/src/Opus/SCREEN2.C"
    "${MSWORD_ROOT}/src/Opus/SPELL.C"
    "${MSWORD_ROOT}/src/Opus/SYSCHG.C"
)

# Mirrors the opus_x64_runtime target: heap/segment runtime, SDM dialog
# runtime, translated assembly, and modern-format import/export.
set(OPUS_RUNTIME_SOURCES
    original/opus_original_chupper.c
    original/opus_doc_codec.c
    original/opus_elx_dispatch.cpp
    original/opus_startup_diagnostics.cpp
    original/opus_win16_platform.cpp
    original/opus_x64_heap.cpp
    original/opus_x64_layout.c
    original/opus_asm_fetchn2.cpp
    original/opus_asm_resn.cpp
    original/opus_asm_resn_core.cpp
    original/opus_asm_resn_plc.cpp
    original/opus_asm_resn2.cpp
    original/opus_asm_resn2_access.cpp
    original/opus_asm_resn2_pl.cpp
    original/opus_asm_resn2_sttb.cpp
    original/opus_asm_sttb.cpp
    original/opus_asm_search.cpp
    original/opus_sdm_cab.cpp
    original/opus_sdm_runtime.cpp
    original/opus_modern_path.cpp
    original/opus_markdown.cpp
    original/opus_image_convert.cpp
    # opus_modern_formats.cpp (DOCX/PDF export) requires Windows OPC COM
    # (msopc.h); excluded on macOS until replaced. Link stubs live in the
    # backend.
)
list(TRANSFORM OPUS_RUNTIME_SOURCES PREPEND "${MSWORD_ROOT}/src/port/")

# Weak default implementations for the whole win32 shim surface. Not linked
# into anything yet; real backend implementations override them at link time.
add_library(word_backend_stubs STATIC backend/win32_stubs.c
    backend/win32_stubs2.c
)
target_include_directories(word_backend_stubs PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/win32shim/include")
set_target_properties(word_backend_stubs PROPERTIES C_STANDARD 11)

add_library(opus_engine STATIC ${OPUS_ENGINE_SOURCES} ${OPUS_RUNTIME_SOURCES})
target_include_directories(opus_engine PRIVATE
    "${OPUS_GEN_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/win32shim/include"
    "${MSWORD_ROOT}/src/port/original"
    "${MSWORD_ROOT}/src/Opus/wordtech"
    "${MSWORD_ROOT}/src/Opus/lib"
    "${MSWORD_ROOT}/src/Opus/dlg"
    "${MSWORD_ROOT}/src/Opus/resource"
    "${MSWORD_ROOT}/src/Opus"
)
target_compile_definitions(opus_engine PRIVATE
    WIN WIN23 CRLF NONATIVE OPUS_X64 OPUS_MACOS NOMINMAX)
target_compile_options(opus_engine PRIVATE
    -funsigned-char -fms-extensions -w
    -Wno-return-mismatch -Wno-implicit-function-declaration
    -Wno-implicit-int -Wno-int-conversion
    -Wno-incompatible-pointer-types
    -Wno-incompatible-function-pointer-types
    $<$<COMPILE_LANGUAGE:C>:-std=gnu89>
    $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17>
)

# ---- WORD1: the application --------------------------------------------
add_executable(WORD1 backend/wb_main.c)
set_target_properties(WORD1 PROPERTIES LINKER_LANGUAGE CXX)
target_include_directories(WORD1 PRIVATE win32shim/include driver)
target_link_libraries(WORD1 PRIVATE
    -Wl,-force_load,$<TARGET_FILE:opus_engine>
    -Wl,-force_load,$<TARGET_FILE:word_backend>
    opus_engine
    word_backend
    word_backend_stubs
    word_driver
    "-framework CoreFoundation"
    "-framework CoreGraphics"
    "-framework ImageIO"
)
add_dependencies(WORD1 opus_engine word_backend word_backend_stubs)

# ---- Reproducible macOS application and release archive ----------------
set(WORD_MACOS_APP_NAME "Microsoft Word 1.1a")
set(WORD_MACOS_PACKAGE_OUTPUT_DIR "${MSWORD_ROOT}/dist" CACHE PATH
    "Directory for the packaged macOS app and release ZIP")
configure_file(
    package/Info.plist.in
    "${CMAKE_CURRENT_BINARY_DIR}/package/Info.plist"
    @ONLY
)
add_custom_target(package_macos
    COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/package/package_macos.sh"
        "${MSWORD_ROOT}"
        "$<TARGET_FILE:WORD1>"
        "${CMAKE_CURRENT_BINARY_DIR}/package/Info.plist"
        "${WORD_MACOS_PACKAGE_OUTPUT_DIR}"
        "$<TARGET_FILE:SDL2::SDL2>"
        "$<TARGET_FILE:SDL2_ttf::SDL2_ttf>"
    DEPENDS
        WORD1
        package/package_macos.sh
        package/Info.plist.in
        package/README.txt
        package/VINTAGE-CORPUS.txt
        package/demo_documents.txt
        package/vintage_documents.txt
        "${MSWORD_ROOT}/src/port/icons/ICON2_1.ico"
        "${MSWORD_ROOT}/src/OpusProg/README.DOC"
        "${MSWORD_ROOT}/src/OpusProg/techref.doc"
        "${MSWORD_ROOT}/src/OpusEtAl/cashmere/doc/crmanual.doc"
        "${MSWORD_ROOT}/src/OpusEtAl/cashmere/doc/fldtypes.doc"
        "${MSWORD_ROOT}/src/OpusEtAl/cashmere/doc/mathdemo.doc"
        "${MSWORD_ROOT}/src/OpusEtAl/cashmere/doc/srchtest.doc"
    USES_TERMINAL
    VERBATIM
)
