cmake_minimum_required(VERSION 3.28)
if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "")
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
endif()
project(obs-full-backup VERSION 1.3.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
option(ENABLE_TEST_HOOK "Steuerung per Umgebungsvariable fuer automatische Tests" OFF)

set(DEPS "${CMAKE_SOURCE_DIR}/.deps")
set(OBS_SRC "${DEPS}/obs/obs-studio-33.0.3")
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux") # Linux nutzt das Qt der Distribution
  list(APPEND CMAKE_PREFIX_PATH "${DEPS}/qt")
endif()
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

add_compile_definitions(PLUGIN_VERSION="${PROJECT_VERSION}")
if(MSVC)
  add_compile_options(/MP $<$<COMPILE_LANGUAGE:CXX>:/utf-8> $<$<COMPILE_LANGUAGE:CXX>:/W3>)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

add_library(miniz STATIC "${DEPS}/miniz/miniz.c")
target_include_directories(miniz PUBLIC "${DEPS}/miniz")

add_library(core STATIC src/archive.cpp src/rewrite.cpp src/backup.cpp src/restore.cpp)
target_include_directories(core PUBLIC src)
target_link_libraries(core PUBLIC Qt6::Core miniz)

# obsconfig.h wird sonst vom OBS-Build erzeugt
file(WRITE "${CMAKE_BINARY_DIR}/gen/obsconfig.h"
  "#pragma once\n#define OBS_DATA_PATH \"../../data\"\n#define OBS_RELEASE_CANDIDATE 0\n#define OBS_BETA 0\n")
configure_file(cmake/manifest.json.in "${CMAKE_BINARY_DIR}/gen/manifest.json" @ONLY)

add_library(obs-full-backup MODULE src/plugin-main.cpp src/dialog.cpp src/dialog.hpp)
set_target_properties(obs-full-backup PROPERTIES PREFIX "" SKIP_BUILD_RPATH ON)
target_include_directories(obs-full-backup PRIVATE
  "${CMAKE_BINARY_DIR}/gen" "${OBS_SRC}/libobs" "${OBS_SRC}/frontend/api")
target_link_libraries(obs-full-backup PRIVATE core Qt6::Widgets)
if(WIN32)
  target_link_libraries(obs-full-backup PRIVATE
    "${DEPS}/importlibs/obs.lib" "${DEPS}/importlibs/obs-frontend-api.lib")
elseif(APPLE)
  # libobs ist beim Laden schon im Prozess, die Symbole werden dort gefunden
  target_link_options(obs-full-backup PRIVATE -undefined dynamic_lookup)
  target_include_directories(obs-full-backup SYSTEM PRIVATE "${DEPS}/obsdeps/include")
  set_target_properties(obs-full-backup PROPERTIES BUNDLE ON BUNDLE_EXTENSION plugin
    MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.obs-full-backup"
    MACOSX_BUNDLE_BUNDLE_NAME "obs-full-backup"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
else()
  target_link_options(obs-full-backup PRIVATE LINKER:--exclude-libs,ALL)
endif()
if(ENABLE_TEST_HOOK)
  target_compile_definitions(obs-full-backup PRIVATE ENABLE_TEST_HOOK)
endif()

add_executable(obs-full-backup-restore helper/main.cpp)
set_target_properties(obs-full-backup-restore PROPERTIES AUTOMOC OFF WIN32_EXECUTABLE ON
  MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(WIN32)
  target_link_libraries(obs-full-backup-restore PRIVATE shell32 user32)
elseif(NOT APPLE)
  target_link_options(obs-full-backup-restore PRIVATE -static-libstdc++ -static-libgcc)
endif()

add_executable(core-test tests/core-test.cpp)
target_compile_definitions(core-test PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(core-test PRIVATE core)

if(APPLE)
  set(DIST "${CMAKE_SOURCE_DIR}/dist/obs-full-backup.plugin")
  set(DATA "${DIST}/Contents/Resources")
  set(COPY_PLUGIN ${CMAKE_COMMAND} -E copy_directory $<TARGET_BUNDLE_DIR:obs-full-backup> "${DIST}")
  # Ohne Apple-Zertifikat nur eine lokale Signatur; Apple-Chips verlangen mindestens diese
  set(SIGN COMMAND codesign --force --sign - "${DATA}/obs-full-backup-restore"
           COMMAND codesign --force --sign - "${DIST}")
else()
  set(DIST "${CMAKE_SOURCE_DIR}/dist/obs-full-backup")
  set(DATA "${DIST}/data")
  set(COPY_PLUGIN ${CMAKE_COMMAND} -E copy $<TARGET_FILE:obs-full-backup> "${DIST}/")
endif()
add_custom_target(package ALL
  COMMAND ${CMAKE_COMMAND} -E rm -rf "${DIST}"
  COMMAND ${CMAKE_COMMAND} -E make_directory "${DATA}"
  COMMAND ${COPY_PLUGIN}
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/data" "${DATA}"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_BINARY_DIR}/gen/manifest.json" "${DATA}/"
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:obs-full-backup-restore> "${DATA}/"
  ${SIGN}
  DEPENDS obs-full-backup obs-full-backup-restore)
