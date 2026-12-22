# Flowy 2.0 — the C++ program (ROADMAP_V2.md). Configure with a preset (CMakePresets.json):
#   Windows (VS Code: F5, or run.bat):   cmake --preset windows-dev  &&  cmake --build --preset windows-dev
#   Linux (the assistant's server):      cmake --preset linux-dev    &&  cmake --build --preset linux-dev
cmake_minimum_required(VERSION 3.25)
project(Flowy VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets Svg Test)
qt_standard_project_setup()

set(FLOWY_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")          # the repository (assets/, presets/ …)

if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8 /Zc:__cplusplus /MP)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# ---------------------------------------------------------------------------------------------- physics (no Qt)
add_library(flowy_physics STATIC
    src/physics/ddouble.h
    src/physics/element.h src/physics/element.cpp
    src/physics/images.h src/physics/images.cpp
    src/physics/field.h src/physics/field.cpp
    src/physics/validation.h src/physics/validation.cpp
    src/physics/tracer.h src/physics/tracer.cpp
    src/physics/origin.h src/physics/origin.cpp
    src/physics/stagnation.h src/physics/stagnation.cpp
    src/physics/bodies.h src/physics/bodies.cpp
    src/physics/surface.h src/physics/surface.cpp
    src/physics/parallel.h src/physics/parallel.cpp
    src/physics/particles.h src/physics/particles.cpp
    src/physics/verification.h src/physics/verification.cpp
)
target_include_directories(flowy_physics PUBLIC src)
find_package(Threads REQUIRED)
target_link_libraries(flowy_physics PUBLIC Threads::Threads)   # (Tracer::freeTrace: every core)

# ---------------------------------------------------------------------------------------------- model (no Qt)
add_library(flowy_model STATIC
    src/model/json.h src/model/json.cpp
    src/model/scene_file.h src/model/scene_file.cpp
    src/model/scene_model.h src/model/scene_model.cpp
)
target_link_libraries(flowy_model PUBLIC flowy_physics)

# ---------------------------------------------------------------------------------------------- core library
# Everything except main(): the program and the tests link the same code.
add_library(flowy_core STATIC
    src/app_info.h src/app_settings.h
    src/system_info.h src/system_info.cpp
    src/theme/theme.h src/theme/theme.cpp src/theme/theme_data.inc
    src/theme/stylesheet.h src/theme/stylesheet.cpp
    src/chrome/header.h src/chrome/header.cpp
    src/chrome/cards.h src/chrome/cards.cpp
    src/chrome/icons.h src/chrome/icons.cpp
    src/chrome/palette.h src/chrome/palette.cpp
    src/chrome/window_chrome.h src/chrome/window_chrome.cpp
    src/plot/view.h src/plot/view.cpp
    src/plot/ticks.h src/plot/ticks.cpp
    src/plot/grid.h src/plot/grid.cpp
    src/plot/wall_geometry.h src/plot/wall_geometry.cpp
    src/plot/frame_meter.h src/plot/frame_meter.cpp
    src/plot/frame_hud.h src/plot/frame_hud.cpp
    src/plot/stream_field.h src/plot/stream_field.cpp
    src/plot/stream_gl.h src/plot/stream_gl.cpp
    src/plot/field_maps.h src/plot/field_maps.cpp
    src/plot/field_render.h src/plot/field_render.cpp
    src/plot/body_shapes.h src/plot/body_shapes.cpp
    src/plot/stream_truth.h src/plot/stream_truth.cpp
    src/plot/drawn_lines.h src/plot/drawn_lines.cpp
    src/plot/anim_raster.h src/plot/anim_raster.cpp
    src/plot/anim_gl.h src/plot/anim_gl.cpp
    src/plot/pulse_lines.h src/plot/pulse_lines.cpp
    src/verify/program_checks.h src/verify/program_checks.cpp
    src/verify/report.h src/verify/report.cpp
    src/export/cli_export.h src/export/cli_export.cpp
    src/help/guide_text.h src/help/guide_text.cpp
    src/help/user_guide.h src/help/user_guide.cpp
    src/help/verification_dialog.h src/help/verification_dialog.cpp
    src/help/conventions_dialog.h src/help/conventions_dialog.cpp
    src/help/computer_dialog.h src/help/computer_dialog.cpp
    src/app/loading_screen.h src/app/loading_screen.cpp
    src/export/data_tables.h src/export/data_tables.cpp
    src/export/figure.h src/export/figure.cpp
    src/export/gif_writer.h src/export/gif_writer.cpp
    src/export/video_writer.h src/export/video_writer.cpp
    src/plot/plot_widget.h src/plot/plot_widget.cpp src/plot/gpu_report.cpp src/plot/plot_editing.cpp src/plot/plot_surface.cpp
        src/plot/plot_anim.cpp src/plot/plot_export.cpp src/plot/plot_warmup.cpp
    src/window/main_window.h src/window/main_window.cpp
    src/window/plot_card.h src/window/plot_card.cpp
    src/window/panels.h src/window/panels.cpp
    src/window/gpu_panel.h src/window/gpu_panel.cpp
    src/window/element_specs.h src/window/element_specs.cpp
    src/window/element_dialog.h src/window/element_dialog.cpp
    src/window/shortcuts.h src/window/shortcuts.cpp
    src/window/issues_popup.h src/window/issues_popup.cpp
    src/window/main_files.cpp src/window/main_export.cpp
    src/window/export_dialogs.h src/window/export_dialogs.cpp
    src/window/surface_panel.h src/window/surface_panel.cpp
    src/app/errors.h src/app/errors.cpp
    src/app/recovery.h src/app/recovery.cpp
    src/app/recent_files.h src/app/recent_files.cpp
    src/app/settings_from_1x.h src/app/settings_from_1x.cpp
    src/app/hardware.h src/app/hardware.cpp
    src/app/gpu_mode.h src/app/gpu_mode.cpp
    src/window/window_host.h src/window/window_host.cpp
    src/dev/compare_1x.h src/dev/compare_1x.cpp
    src/dev/benchmark.h src/dev/benchmark.cpp
    src/dev/startup_check.h src/dev/startup_check.cpp
    src/beaver/art.h src/beaver/art.cpp
    src/beaver/lines.h src/beaver/lines.cpp
    src/beaver/bubble.h src/beaver/bubble.cpp
    src/beaver/beaver.h src/beaver/beaver.cpp
    src/beaver/spotlight.h src/beaver/spotlight.cpp
    src/beaver/tour.h src/beaver/tour.cpp
)
target_include_directories(flowy_core PUBLIC src)
target_link_libraries(flowy_core PUBLIC flowy_model Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets Qt6::Svg)
target_compile_definitions(flowy_core PUBLIC FLOWY_BUILD_TYPE="$<IF:$<CONFIG:>,unknown,$<CONFIG>>")
if(WIN32)
    target_link_libraries(flowy_core PUBLIC dwmapi dxgi)
endif()

# the repository's folder (golden data, presets) for the development program and the tests: written into a header,
# not passed on the command line (his path has a "İ"; a generated UTF-8 file keeps it intact). Gone at V2-26.
get_filename_component(FLOWY_REPO_DIR "${FLOWY_ROOT}" ABSOLUTE)
configure_file(src/dev/repo_dir.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/repo_dir.h" @ONLY)
target_include_directories(flowy_core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")

# fonts bundled into the program (assets/fonts, SIL OFL): ":/fonts/…"
file(GLOB_RECURSE FLOWY_FONTS RELATIVE "${FLOWY_ROOT}/assets" CONFIGURE_DEPENDS "${FLOWY_ROOT}/assets/fonts/*.ttf")
set(FLOWY_FONT_FILES)
foreach(f IN LISTS FLOWY_FONTS)
    list(APPEND FLOWY_FONT_FILES "${FLOWY_ROOT}/assets/${f}")
endforeach()
qt_add_resources(flowy_core "fonts" PREFIX "/" BASE "${FLOWY_ROOT}/assets" FILES ${FLOWY_FONT_FILES})

# the GPU programs (GLSL): ":/shaders/…"
file(GLOB FLOWY_SHADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.vert" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.frag")
qt_add_resources(flowy_core "shaders" PREFIX "/shaders" BASE "${CMAKE_CURRENT_SOURCE_DIR}/shaders" FILES ${FLOWY_SHADERS})

# the beaver's words (cpp/data/beaver_lines.json, from 1.x app/beaver/lines.py + faq.py): ":/beaver/…"
qt_add_resources(flowy_core "beaver" PREFIX "/beaver" BASE "${CMAKE_CURRENT_SOURCE_DIR}/data"
                 FILES "${CMAKE_CURRENT_SOURCE_DIR}/data/beaver_lines.json")

# ---------------------------------------------------------------------------------------------- the program
qt_add_executable(Flowy WIN32 src/main.cpp)
target_link_libraries(Flowy PRIVATE flowy_core)

# ---------------------------------------------------------------------------------------------- tests
enable_testing()
# the folder that holds Qt's DLLs (Windows needs it on PATH to start the tests): where Qt6Core really is
# (the official installer: <qt>/bin; conda-forge: <env>/Library/bin, not QT6_INSTALL_BINS = lib/qt6/bin)
get_target_property(_qtcore Qt6::Core IMPORTED_LOCATION_RELEASE)
if(NOT _qtcore)
    get_target_property(_qtcore Qt6::Core IMPORTED_LOCATION)
endif()
get_filename_component(FLOWY_QT_DLL_DIR "${_qtcore}" DIRECTORY)
set(FLOWY_TEST_PLATFORM "offscreen" CACHE STRING "Qt platform for the tests (offscreen, windows, xcb …)")
# flowy_test(name [NATIVE_ON_WINDOWS]): NATIVE_ON_WINDOWS = the test needs the real graphics card (Windows: the
# native platform; elsewhere the offscreen platform, where it skips itself)
function(flowy_test name)
    qt_add_executable(${name} tests/${name}.cpp)
    target_link_libraries(${name} PRIVATE flowy_core Qt6::Test)
    add_test(NAME ${name} COMMAND ${name} -v2)            # -v2: every step is printed (a hang shows where)
    set(_platform "QT_QPA_PLATFORM=${FLOWY_TEST_PLATFORM};")
    if(WIN32 AND "NATIVE_ON_WINDOWS" IN_LIST ARGN)
        set(_platform "")
    endif()
    # (a hang is still caught; the limits leave room for a 2-core machine running two tests at once — the server)
    set_tests_properties(${name} PROPERTIES
        TIMEOUT 300
        ENVIRONMENT "${_platform}QTEST_FUNCTION_TIMEOUT=150000;FLOWY_SETTINGS_NAME=Flowy 2 (tests)")
    if(WIN32)
        set_tests_properties(${name} PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${FLOWY_QT_DLL_DIR}")
    endif()
endfunction()
flowy_test(test_core)
flowy_test(test_physics)
flowy_test(test_scene_file)
flowy_test(test_plot)
flowy_test(test_stream)
flowy_test(test_edit)
flowy_test(test_files)
flowy_test(test_surface)
flowy_test(test_anim)
flowy_test(test_export)
flowy_test(test_help)
flowy_test(test_startup)
flowy_test(test_beaver)
flowy_test(test_tour)
flowy_test(test_gpu NATIVE_ON_WINDOWS)
