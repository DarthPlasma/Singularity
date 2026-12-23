cmake_minimum_required(VERSION 3.21)
project(singularity VERSION 0.8.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

if(MSVC)
  add_compile_options(/utf-8 /W3 /permissive-)
  add_compile_definitions(_USE_MATH_DEFINES NOMINMAX)
else()
  add_compile_options(-Wall -Wextra -Wno-sign-compare)
endif()

option(SINGULARITY_WITH_QT "Build the Qt application" ON)

# ---------------------------------------------------------------- core
add_library(singcore STATIC
  src/core/i18n.cpp
  src/core/units.cpp
  src/core/quad.cpp
  src/core/cquad.cpp
  src/core/expr.cpp
  src/core/reference.cpp
  src/core/extrema.cpp src/core/field.cpp src/core/space.cpp src/core/richtext.cpp
  src/core/elements.cpp
  src/core/tables.cpp
  src/core/worksheet.cpp
  src/core/textio.cpp src/core/zip.cpp src/core/cells.cpp
  src/core/linalg.cpp
  src/core/lsq.cpp
  src/core/spline.cpp
  src/eis/circuit.cpp
  src/eis/eisfit.cpp
  src/volt/volt.cpp
  src/chrom/chrom.cpp
  src/peaks/peaks.cpp
  src/dsp/dsp.cpp
  src/stats/stats.cpp
  src/stats/tests.cpp src/electro/kinetics.cpp src/electro/battery.cpp src/electro/methods.cpp
)
target_include_directories(singcore PUBLIC src)

# ---------------------------------------------------------------- tests
enable_testing()
add_executable(sing-tests tests/test_core.cpp)
target_link_libraries(sing-tests PRIVATE singcore)
target_compile_definitions(sing-tests PRIVATE SING_TEST_DATA="${CMAKE_SOURCE_DIR}/tests/data")
add_test(NAME core COMMAND sing-tests)

# ---------------------------------------------------------------- app
if(SINGULARITY_WITH_QT)
  find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Svg Network)
  qt_standard_project_setup()
  file(GLOB APP_SOURCES CONFIGURE_DEPENDS src/app/*.cpp src/app/*.h)
  # The icons (scripts/make-icons.sh draws them from resources/icon/singularity.svg)
  set(ICON_DIR ${CMAKE_SOURCE_DIR}/resources/icon)
  set(APP_ICON_FILES)
  if(APPLE AND EXISTS ${ICON_DIR}/singularity.icns)
    set(APP_ICON_FILES ${ICON_DIR}/singularity.icns)
    set_source_files_properties(${ICON_DIR}/singularity.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  elseif(WIN32 AND EXISTS ${ICON_DIR}/singularity.ico)
    set(APP_ICON_FILES ${ICON_DIR}/singularity.rc)
  endif()
  qt_add_executable(Singularity MACOSX_BUNDLE WIN32 ${APP_SOURCES} ${APP_ICON_FILES})
  target_link_libraries(Singularity PRIVATE singcore Qt6::Widgets Qt6::Svg Qt6::Network)
  set_target_properties(Singularity PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "Singularity"
    MACOSX_BUNDLE_ICON_FILE "singularity.icns"
    MACOSX_BUNDLE_GUI_IDENTIFIER "it.singularity.app"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
  target_compile_definitions(Singularity PRIVATE SINGULARITY_VERSION="${PROJECT_VERSION}")
  # the texts in the other languages (Italian -> each), see scripts/i18n.py
  qt_add_resources(Singularity "i18n" PREFIX "/i18n" BASE resources/i18n FILES resources/i18n/en.json resources/i18n/fr.json resources/i18n/de.json resources/i18n/es.json resources/i18n/pl.json)
  qt_add_resources(Singularity "python" PREFIX "/python" BASE resources/python FILES resources/python/singularity.py)
  if(EXISTS ${ICON_DIR}/singularity.png)
    # the windows' icon (and the Linux one)
    qt_add_resources(Singularity "icon" PREFIX "/icon" BASE resources/icon FILES resources/icon/singularity.png)
  endif()
endif()
