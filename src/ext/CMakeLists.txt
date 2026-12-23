# AAFugo REAPER extension: reaper_aafugo.dll / .dylib / .so

# What talks to REAPER: the entry point, the actions and the menu, the export step by step, and what it needs from the
# open project.
set(EXT_SRC main.cpp actions.cpp extension_menu.cpp export_flow.cpp render.cpp video.cpp sort_items.cpp settings.cpp
            messages.cpp)
# The AAFugo windows (terminal, export window, boarding pass) are drawn by hand on a shared base
# (ui_kit, gfx) with the drawing pieces they share with OLAAF: the look's colors (theme), smooth rounded
# shapes (round), the dmajorsound mark (logo) and the embedded fonts Mulish and Red Hat Mono (fonts,
# fonts_data on Windows and Mac). They know nothing about REAPER.
list(APPEND EXT_SRC terminal.cpp export_dialog.cpp boarding_pass.cpp session_facts.cpp targets.cpp ui_kit.cpp gfx.cpp
            theme.cpp round.cpp logo.cpp fonts.cpp menu.cpp)
# The log, the update check with its download, and opening things with the system.
list(APPEND EXT_SRC log.cpp update.cpp http.cpp system.cpp)
if(WIN32 OR APPLE)
  list(APPEND EXT_SRC fonts_data.cpp)
endif()
set(SWELL ${PROJECT_SOURCE_DIR}/third_party/reaper-sdk/WDL/swell)
if(APPLE)
  list(APPEND EXT_SRC ${SWELL}/swell-modstub.mm)
  set_source_files_properties(${SWELL}/swell-modstub.mm PROPERTIES COMPILE_FLAGS "-x objective-c++")
elseif(UNIX)
  list(APPEND EXT_SRC ${SWELL}/swell-modstub-generic.cpp)
endif()
add_library(reaper_aafugo MODULE ${EXT_SRC})
target_link_libraries(reaper_aafugo PRIVATE aafugo_core)
# reaper_plugin.h finds "../WDL/swell/swell.h" next to it on mac/linux
target_include_directories(reaper_aafugo PRIVATE ${PROJECT_SOURCE_DIR}/third_party/reaper-sdk/sdk)
# the export window includes swell.h and swell-dlggen.h directly
target_include_directories(reaper_aafugo PRIVATE ${SWELL})
set_target_properties(reaper_aafugo PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden)

if(NOT WIN32)
  target_compile_definitions(reaper_aafugo PRIVATE SWELL_PROVIDED_BY_APP)
else()
  target_link_libraries(reaper_aafugo PRIVATE shell32 ole32 gdi32 gdiplus winhttp)
endif()

if(APPLE)
  set_target_properties(reaper_aafugo PROPERTIES SUFFIX ".dylib")
  target_link_options(reaper_aafugo PRIVATE -undefined dynamic_lookup)
  target_link_libraries(reaper_aafugo PRIVATE "-framework AppKit" "-framework CoreText" "-framework CoreGraphics")
elseif(UNIX)
  set_target_properties(reaper_aafugo PROPERTIES SUFFIX ".so")
  target_link_libraries(reaper_aafugo PRIVATE pthread dl)
endif()


# update check and download over HTTPS: WinHTTP on Windows, the system libcurl on macOS (and Linux, if present)
if(APPLE)
  target_link_libraries(reaper_aafugo PRIVATE curl)
  target_compile_definitions(reaper_aafugo PRIVATE AAFUGO_HAVE_CURL)
elseif(UNIX)
  find_package(CURL QUIET)
  if(CURL_FOUND)
    target_link_libraries(reaper_aafugo PRIVATE CURL::libcurl)
    target_compile_definitions(reaper_aafugo PRIVATE AAFUGO_HAVE_CURL)
  endif()
endif()

# a check run by the GitHub build: downloads a released installer the way the update menu does
add_executable(aafugo_update_test ../../tests/update_download.cpp update.cpp http.cpp system.cpp)
target_link_libraries(aafugo_update_test PRIVATE aafugo_core)
set_target_properties(aafugo_update_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
if(WIN32)
  target_link_libraries(aafugo_update_test PRIVATE winhttp shell32)
  target_compile_definitions(aafugo_update_test PRIVATE UNICODE _UNICODE)
elseif(APPLE)
  target_link_libraries(aafugo_update_test PRIVATE curl)
  target_compile_definitions(aafugo_update_test PRIVATE AAFUGO_HAVE_CURL)
else()
  if(CURL_FOUND)
    target_link_libraries(aafugo_update_test PRIVATE CURL::libcurl)
    target_compile_definitions(aafugo_update_test PRIVATE AAFUGO_HAVE_CURL)
  endif()
  target_link_libraries(aafugo_update_test PRIVATE pthread)
endif()
