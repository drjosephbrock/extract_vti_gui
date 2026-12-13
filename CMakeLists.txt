cmake_minimum_required(VERSION 3.28)
# C is required so find_package(MPI) creates MPI::MPI_C, which an MPI-enabled VTK links against.
project(extract_vti VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Without a build type nothing is optimised and extraction runs 3-7x slower; default to Release.
# Pass -DCMAKE_BUILD_TYPE=Debug for a debug build.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
    message(STATUS "No CMAKE_BUILD_TYPE given: building Release")
endif()

# Pass -DVTK_DIR=... -DHDF5_ROOT=... (and later -DQt6_DIR=...) when they aren't on a system prefix.
find_package(MPI QUIET COMPONENTS C)
find_package(HDF5 REQUIRED COMPONENTS C)
find_package(Threads REQUIRED)
# The GUI needs Qt and VTK's rendering modules; without it only the libraries and tests build.
option(EVTI_BUILD_GUI "Build the extract_vti_gui application" ON)
if(EVTI_BUILD_GUI)
    find_package(Qt6 6.7 REQUIRED COMPONENTS Core Gui Widgets OpenGLWidgets Svg Concurrent)
    qt_standard_project_setup()
    find_package(VTK REQUIRED COMPONENTS
        CommonCore CommonDataModel CommonMath IOXML
        CommonColor
        CommonTransforms
        FiltersCore
        FiltersSources
        FiltersGeneral
        RenderingCore
        RenderingOpenGL2
        RenderingVolume
        RenderingVolumeOpenGL2   # vtkGPUVolumeRayCastMapper
        RenderingAnnotation      # vtkAxesActor, vtkScalarBarActor
        RenderingFreeType
        InteractionStyle
        InteractionWidgets       # vtkOrientationMarkerWidget
        GUISupportQt             # QVTKOpenGLNativeWidget
    )
else()
    find_package(VTK QUIET COMPONENTS CommonCore CommonDataModel CommonMath IOXML)
endif()

if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8)
    add_compile_definitions(NOMINMAX _CRT_SECURE_NO_WARNINGS _USE_MATH_DEFINES)
else()
    add_compile_options(-Wall -Wextra)
endif()

# ---- VTI writer: C++ port of docs/vti_writer.f90 (ADR 0001); no Qt, no VTK ----
add_library(evti_vti STATIC
    src/vti/vti_writer.cpp src/vti/vti_writer.h
)
target_include_directories(evti_vti PUBLIC ${CMAKE_SOURCE_DIR}/src)

# ---- US3D grid.h5 / data.h5 readers (HDF5; no Qt, no VTK) ----
add_library(evti_us3d STATIC
    src/us3d/hdf5_util.cpp src/us3d/hdf5_util.h
    src/us3d/us3d_grid.cpp src/us3d/us3d_grid.h
    src/us3d/us3d_data.cpp src/us3d/us3d_data.h
)
target_include_directories(evti_us3d PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(evti_us3d PUBLIC HDF5::HDF5)

# ---- Extraction core: boxes, binning, outside test, fill (ADR 0002-0004, 0007); no Qt, VTK or HDF5 ----
add_library(evti_core STATIC
    src/core/quaternion.cpp src/core/quaternion.h
    src/core/extraction_box.cpp src/core/extraction_box.h
    src/core/binning.cpp src/core/binning.h
    src/core/outside_test.cpp src/core/outside_test.h
    src/core/fill.cpp src/core/fill.h
    src/core/extraction.cpp src/core/extraction.h
)
target_include_directories(evti_core PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(evti_core PUBLIC Threads::Threads)

# ---- Export: a box's extraction + a datafile -> a VTI image (ADR 0005, 0010) ----
add_library(evti_extract STATIC
    src/extract/export_vti.cpp src/extract/export_vti.h
)
target_link_libraries(evti_extract PUBLIC evti_core evti_vti evti_us3d)

# ---- GUI (ADR 0013) ----
if(EVTI_BUILD_GUI)
    # The session model and background jobs: Qt Core only, no VTK (testable headless).
    add_library(evti_app STATIC
        src/app/project.cpp src/app/project.h
        src/app/jobs.cpp src/app/jobs.h
        src/app/colormaps.cpp src/app/colormaps.h
        src/app/session.cpp src/app/session.h
    )
    set_target_properties(evti_app PROPERTIES AUTOMOC ON)
    target_link_libraries(evti_app PUBLIC evti_extract Qt6::Core Qt6::Gui)

    qt_add_executable(extract_vti_gui
        src/main.cpp
        src/gui/action_icons.cpp src/gui/action_icons.h
        src/gui/box_panel.cpp src/gui/box_panel.h
        src/gui/dialogs.cpp src/gui/dialogs.h
        src/gui/interactor_style.cpp src/gui/interactor_style.h
        src/gui/main_window.cpp src/gui/main_window.h
        src/gui/preferences.cpp src/gui/preferences.h
        src/gui/self_test.cpp src/gui/self_test.h
        src/gui/transfer_function_panel.cpp src/gui/transfer_function_panel.h
        src/gui/transform_gizmo.cpp src/gui/transform_gizmo.h
        src/gui/viewport.cpp src/gui/viewport.h
        src/gui/zone_panel.cpp src/gui/zone_panel.h
    )
    file(GLOB ICONS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/resources/icons/*.svg)
    qt_add_resources(extract_vti_gui "icons" PREFIX "/icons" BASE ${CMAKE_SOURCE_DIR}/resources/icons FILES ${ICONS})
    set_target_properties(extract_vti_gui PROPERTIES WIN32_EXECUTABLE ON MACOSX_BUNDLE ON
        MACOSX_BUNDLE_BUNDLE_NAME "Extract VTI")
    target_link_libraries(extract_vti_gui PRIVATE evti_app Qt6::Widgets Qt6::OpenGLWidgets Qt6::Svg Qt6::Concurrent
        ${VTK_LIBRARIES})
    vtk_module_autoinit(TARGETS extract_vti_gui MODULES ${VTK_LIBRARIES})
endif()

# ---- Tests: tests/test_<name>.cpp, plain asserts ----
enable_testing()
function(evti_add_test name)
    add_executable(test_${name} tests/test_${name}.cpp)
    target_link_libraries(test_${name} PRIVATE ${ARGN})
    target_compile_definitions(test_${name} PRIVATE EVTI_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data")
    add_test(NAME ${name} COMMAND test_${name})
endfunction()

evti_add_test(vti_writer evti_vti)
evti_add_test(us3d_io evti_us3d)
# The real case in example/ (not part of the sources); the test is skipped when it's absent.
evti_add_test(us3d_example evti_us3d)
target_compile_definitions(test_us3d_example PRIVATE EVTI_EXAMPLE_DIR="${CMAKE_SOURCE_DIR}/example")
set_tests_properties(us3d_example PROPERTIES SKIP_RETURN_CODE 77)
evti_add_test(core evti_core)
evti_add_test(extract_example evti_extract)
target_compile_definitions(test_extract_example PRIVATE EVTI_EXAMPLE_DIR="${CMAKE_SOURCE_DIR}/example")
set_tests_properties(extract_example PROPERTIES SKIP_RETURN_CODE 77)
if(EVTI_BUILD_GUI)
    evti_add_test(session evti_app)
    # Opens a window: needs a desktop session. Screenshots go to build/gui_selftest.
    add_test(NAME gui_selftest COMMAND extract_vti_gui --selftest ${CMAKE_SOURCE_DIR}/example/grid.h5
        ${CMAKE_SOURCE_DIR}/example/data.h5 ${CMAKE_BINARY_DIR}/gui_selftest)
    set_tests_properties(gui_selftest PROPERTIES LABELS gui TIMEOUT 120)
    if(NOT EXISTS ${CMAKE_SOURCE_DIR}/example/data.h5)
        set_tests_properties(gui_selftest PROPERTIES DISABLED ON)
    endif()
endif()
if(VTK_FOUND)
    evti_add_test(vti_readback evti_vti ${VTK_LIBRARIES})
    vtk_module_autoinit(TARGETS test_vti_readback MODULES ${VTK_LIBRARIES})
else()
    message(STATUS "VTK not found: skipping the vti_readback test")
endif()
