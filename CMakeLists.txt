cmake_minimum_required(VERSION 3.28)
project(downstream-keyer-preview LANGUAGES C CXX)

if(NOT WIN32)
  message(FATAL_ERROR "This build targets OBS on Windows.")
endif()

set(OBS_SOURCE_DIR "" CACHE PATH "Source tree matching the target OBS executable")
set(OBS_IMPORT_DIR "" CACHE PATH "Import libraries from the target OBS version")
file(STRINGS "${OBS_SOURCE_DIR}/libobs/obs-config.h" SJ_OBS_VERSION REGEX "^#define LIBOBS_API_MAJOR_VER +33$")
if(NOT SJ_OBS_VERSION)
  message(FATAL_ERROR "SJ series requires OBS 33 headers")
endif()
set(OBS_STOCK_EXECUTABLE "" CACHE FILEPATH "Official OBS executable verified against the frontend headers")
set(DSK_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/plugin" CACHE PATH "Downstream Keyer source tree")
set(DSK_VERSION "1.0.8" CACHE STRING "Version shown in the Downstream Keyer dock")
set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Widgets)
foreach(name obs obs-frontend-api)
  add_library(${name} SHARED IMPORTED)
  set_target_properties(${name} PROPERTIES IMPORTED_IMPLIB "${OBS_IMPORT_DIR}/${name}.lib")
endforeach()

set(OBS_RELEASE_CANDIDATE 0)
set(OBS_BETA 0)
configure_file("${OBS_SOURCE_DIR}/libobs/obsconfig.h.in" "${CMAKE_CURRENT_BINARY_DIR}/generated/obsconfig.h")
set(PROJECT_VERSION "${DSK_VERSION}")
configure_file("${DSK_SOURCE_DIR}/version.h.in" "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h")

add_library(downstream-keyer MODULE)
target_sources(downstream-keyer PRIVATE
  "${DSK_SOURCE_DIR}/downstream-keyer.cpp"
  "${DSK_SOURCE_DIR}/downstream-keyer.hpp"
  "${DSK_SOURCE_DIR}/downstream-keyer-dock.cpp"
  "${DSK_SOURCE_DIR}/downstream-keyer-dock.hpp"
  "${DSK_SOURCE_DIR}/name-dialog.cpp"
  "${DSK_SOURCE_DIR}/name-dialog.hpp"
  "${DSK_SOURCE_DIR}/output-source.c"
)
if(EXISTS "${DSK_SOURCE_DIR}/preview-renderer.cpp")
  target_sources(downstream-keyer PRIVATE "${DSK_SOURCE_DIR}/preview-renderer.cpp")
  if(OBS_STOCK_EXECUTABLE)
    file(SHA256 "${OBS_STOCK_EXECUTABLE}" OBS_STOCK_SHA256)
    target_compile_definitions(downstream-keyer PRIVATE DSK_STOCK_OBS_SHA256="${OBS_STOCK_SHA256}")
    target_include_directories(downstream-keyer PRIVATE "${OBS_SOURCE_DIR}/frontend")
  endif()
endif()
target_include_directories(downstream-keyer PRIVATE
  "${OBS_SOURCE_DIR}/libobs"
  "${OBS_SOURCE_DIR}/frontend/api"
  "${OBS_SOURCE_DIR}/deps/w32-pthreads"
  "${CMAKE_CURRENT_BINARY_DIR}/generated"
  "${CMAKE_CURRENT_SOURCE_DIR}/host"
)
target_compile_definitions(downstream-keyer PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(downstream-keyer PRIVATE /utf-8 /wd4996)
target_link_libraries(downstream-keyer PRIVATE obs obs-frontend-api Qt6::Core Qt6::Widgets)
set_target_properties(downstream-keyer PROPERTIES PREFIX "")

option(DSK_BUILD_TEST_PROBE "Build the isolated OBS runtime test module" OFF)
if(DSK_BUILD_TEST_PROBE)
  add_library(dsk-preview-test MODULE tests/runtime-probe.cpp)
  target_include_directories(dsk-preview-test PRIVATE
    "${OBS_SOURCE_DIR}/libobs" "${OBS_SOURCE_DIR}/frontend/api" "${CMAKE_CURRENT_BINARY_DIR}/generated")
  target_compile_definitions(dsk-preview-test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(dsk-preview-test PRIVATE obs obs-frontend-api Qt6::Core Qt6::Widgets)
  set_target_properties(dsk-preview-test PROPERTIES PREFIX "")
endif()

set_target_properties(downstream-keyer PROPERTIES OUTPUT_NAME sj-downstream-keyer)
