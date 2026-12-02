cmake_minimum_required(VERSION 3.20)
project(DTM VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

add_compile_definitions(_GNU_SOURCE)
add_compile_options(-Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
option(CTERM_SANITIZE "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(CTERM_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer
                        -fno-sanitize-recover=all)
    add_link_options(-fsanitize=address,undefined)
endif()

find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
pkg_check_modules(CJSON REQUIRED IMPORTED_TARGET libcjson)
pkg_check_modules(XKB REQUIRED IMPORTED_TARGET xkbcommon)
pkg_check_modules(SDL3 REQUIRED IMPORTED_TARGET sdl3)
pkg_check_modules(FREETYPE REQUIRED IMPORTED_TARGET freetype2)
pkg_check_modules(FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig)
pkg_check_modules(PNG REQUIRED IMPORTED_TARGET libpng)
pkg_check_modules(JPEG REQUIRED IMPORTED_TARGET libjpeg)
pkg_check_modules(DRM QUIET IMPORTED_TARGET libdrm)
pkg_check_modules(LIBINPUT REQUIRED IMPORTED_TARGET libinput)
pkg_check_modules(LIBUDEV REQUIRED IMPORTED_TARGET libudev)
pkg_check_modules(WAYLAND_CLIENT QUIET IMPORTED_TARGET wayland-client)
pkg_check_modules(GIFLIB QUIET IMPORTED_TARGET giflib)
if(NOT GIFLIB_FOUND)
    find_path(GIF_INCLUDE_DIR gif_lib.h)
    find_library(GIF_LIBRARY NAMES gif)
    if(GIF_INCLUDE_DIR AND GIF_LIBRARY)
        set(GIFLIB_FOUND TRUE)
    endif()
endif()
find_program(WAYLAND_SCANNER_EXE wayland-scanner)

set(ARGS_DISPATCHER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/args_dispatcher/src"
    CACHE PATH "args_dispatcher include directory")
if(NOT EXISTS "${ARGS_DISPATCHER_DIR}/args.h")
    set(ARGS_DISPATCHER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../args_dispatcher/src")
endif()
if(NOT EXISTS "${ARGS_DISPATCHER_DIR}/args.h")
    message(FATAL_ERROR "args_dispatcher not found at ${ARGS_DISPATCHER_DIR}")
endif()

set(CTERM_CORE_SRC
    src/config.c
    src/theme.c
    src/grid.c
    src/vt.c
    src/terminal.c
    src/layout.c
    src/keys.c
    src/font.c
    src/scene.c
    src/pty.c
    src/view.c
    src/anim_gif.c
    src/actions.c
    src/browser.c
    src/cef_browser.c
    src/keymap.c
    modules/terminal/view_terminal.c
    modules/picture/view_picture.c
    modules/dummy/view_dummy.c
    modules/browser/view_browser.c
    modules/browser/view_cef.c
    modules/greeting/view_greeting.c
    src/commands.c
)

add_library(cterm_core STATIC ${CTERM_CORE_SRC})
target_include_directories(cterm_core PUBLIC include)
if(GIFLIB_FOUND)
    target_compile_definitions(cterm_core PUBLIC CTERM_HAVE_GIF)
    if(TARGET PkgConfig::GIFLIB)
        target_link_libraries(cterm_core PRIVATE PkgConfig::GIFLIB)
    else()
        target_include_directories(cterm_core PRIVATE ${GIF_INCLUDE_DIR})
        target_link_libraries(cterm_core PRIVATE ${GIF_LIBRARY})
    endif()
endif()
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/cef/include/capi/cef_base_capi.h)
    target_compile_definitions(cterm_core PRIVATE CTERM_HAVE_CEF)
    target_include_directories(cterm_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/cef)
endif()
target_include_directories(cterm_core PRIVATE ${ARGS_DISPATCHER_DIR})
target_link_libraries(cterm_core PUBLIC
    Threads::Threads
    ${CMAKE_DL_LIBS}
    PkgConfig::CJSON
    PkgConfig::XKB
    PkgConfig::FREETYPE
    PkgConfig::FONTCONFIG
    PkgConfig::PNG
    PkgConfig::JPEG
    m
    util
)

set(CTERM_EXTRA_SRC)
set(CTERM_PROTO_INCLUDE)
if(WAYLAND_CLIENT_FOUND AND WAYLAND_SCANNER_EXE)
    set(BLUR_XML ${CMAKE_CURRENT_SOURCE_DIR}/protocols/org-kde-kwin-blur.xml)
    set(BLUR_HDR ${CMAKE_CURRENT_BINARY_DIR}/org-kde-kwin-blur-client-protocol.h)
    set(BLUR_SRC ${CMAKE_CURRENT_BINARY_DIR}/org-kde-kwin-blur-protocol.c)
    set(BG_XML ${CMAKE_CURRENT_SOURCE_DIR}/protocols/ext-background-effect-v1.xml)
    set(BG_HDR ${CMAKE_CURRENT_BINARY_DIR}/ext-background-effect-v1-client-protocol.h)
    set(BG_SRC ${CMAKE_CURRENT_BINARY_DIR}/ext-background-effect-v1-protocol.c)
    add_custom_command(
        OUTPUT ${BLUR_HDR}
        COMMAND ${WAYLAND_SCANNER_EXE} client-header ${BLUR_XML} ${BLUR_HDR}
        DEPENDS ${BLUR_XML}
        VERBATIM)
    add_custom_command(
        OUTPUT ${BLUR_SRC}
        COMMAND ${WAYLAND_SCANNER_EXE} private-code ${BLUR_XML} ${BLUR_SRC}
        DEPENDS ${BLUR_XML}
        VERBATIM)
    add_custom_command(
        OUTPUT ${BG_HDR}
        COMMAND ${WAYLAND_SCANNER_EXE} client-header ${BG_XML} ${BG_HDR}
        DEPENDS ${BG_XML}
        VERBATIM)
    add_custom_command(
        OUTPUT ${BG_SRC}
        COMMAND ${WAYLAND_SCANNER_EXE} private-code ${BG_XML} ${BG_SRC}
        DEPENDS ${BG_XML}
        VERBATIM)
    set(CTERM_EXTRA_SRC ${BLUR_HDR} ${BLUR_SRC} ${BG_HDR} ${BG_SRC})
    set(CTERM_PROTO_INCLUDE ${CMAKE_CURRENT_BINARY_DIR})
endif()

set(CTERM_DRM_SRC)
if(DRM_FOUND)
    set(CTERM_DRM_SRC backends/drm/backend_drm.c)
endif()

if(GIFLIB_FOUND)
    add_executable(gif2aascii tools/gif2aascii.c)
    if(TARGET PkgConfig::GIFLIB)
        target_link_libraries(gif2aascii PRIVATE PkgConfig::GIFLIB m)
    else()
        target_include_directories(gif2aascii PRIVATE ${GIF_INCLUDE_DIR})
        target_link_libraries(gif2aascii PRIVATE ${GIF_LIBRARY} m)
    endif()
else()
    message(STATUS "giflib not found: gif2aascii tool disabled")
endif()

add_executable(cterm
    src/main.c
    src/app/app.c
    src/app/app_panes.c
    src/app/app_ui.c
    src/app/app_input.c
    src/app/app_actions.c
    src/app/app_editor.c
    src/app/app_palette.c
    src/app/app_runtime.c
    src/app/app_demo.c
    backends/backend.c
    backends/soft_render.c
    backends/sdl/backend_sdl.c
    backends/fbdev/backend_fbdev.c
    input/linux_input.c
    ${CTERM_DRM_SRC}
    ${CTERM_EXTRA_SRC}
)
set_target_properties(cterm PROPERTIES OUTPUT_NAME dtm)
target_link_libraries(cterm PRIVATE cterm_core PkgConfig::SDL3 PkgConfig::LIBINPUT PkgConfig::LIBUDEV ${CMAKE_DL_LIBS})
target_include_directories(cterm PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/backends)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/cef/include/capi/cef_base_capi.h)
    target_compile_definitions(cterm PRIVATE CTERM_HAVE_CEF)
    target_include_directories(cterm PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/cef)
endif()
if(DRM_FOUND)
    target_compile_definitions(cterm PRIVATE CTERM_HAVE_DRM)
    target_link_libraries(cterm PRIVATE PkgConfig::DRM)
endif()
if(WAYLAND_CLIENT_FOUND AND WAYLAND_SCANNER_EXE)
    target_compile_definitions(cterm PRIVATE CTERM_HAVE_KDE_BLUR)
    target_include_directories(cterm PRIVATE ${CTERM_PROTO_INCLUDE})
    target_link_libraries(cterm PRIVATE PkgConfig::WAYLAND_CLIENT)
endif()

enable_testing()

add_executable(test_term tests/test_term.c)
target_link_libraries(test_term PRIVATE cterm_core)
add_test(NAME term COMMAND test_term)

add_executable(test_config tests/test_config.c)
target_link_libraries(test_config PRIVATE cterm_core)
add_test(NAME config COMMAND test_config ${CMAKE_SOURCE_DIR}/configs/cterm.json)

add_executable(test_layout tests/test_layout.c)
target_link_libraries(test_layout PRIVATE cterm_core)
add_test(NAME layout COMMAND test_layout)

add_executable(test_keys tests/test_keys.c)
target_link_libraries(test_keys PRIVATE cterm_core)
add_test(NAME keys COMMAND test_keys)

add_executable(test_view tests/test_view.c)
target_link_libraries(test_view PRIVATE cterm_core)
add_test(NAME view COMMAND test_view /usr/share/pixmaps/com.visualstudio.code.oss.png)

add_executable(test_commands tests/test_commands.c)
target_link_libraries(test_commands PRIVATE cterm_core)
add_test(NAME commands COMMAND test_commands)

add_executable(test_font tests/test_font.c)
target_link_libraries(test_font PRIVATE cterm_core)
add_test(NAME font COMMAND test_font)

add_executable(test_fb_convert tests/test_fb_convert.c)
target_include_directories(test_fb_convert PRIVATE backends)
add_test(NAME fb_convert COMMAND test_fb_convert)

add_executable(test_soft_render tests/test_soft_render.c backends/soft_render.c)
target_include_directories(test_soft_render PRIVATE backends)
target_link_libraries(test_soft_render PRIVATE cterm_core)
add_test(NAME soft_render COMMAND test_soft_render)

add_executable(test_theme tests/test_theme.c)
target_link_libraries(test_theme PRIVATE cterm_core)
add_test(NAME theme COMMAND test_theme
    ${CMAKE_SOURCE_DIR}/configs/themes/vscode-dark-theme.json
    ${CMAKE_SOURCE_DIR}/configs/themes/vscode-light-theme.json)
