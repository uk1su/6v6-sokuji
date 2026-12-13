cmake_minimum_required(VERSION 3.23)
project(mk_rank_sender VERSION 1.3.1 LANGUAGES CXX)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/local-secrets.cmake" OPTIONAL)
if(NOT ITF_DEFAULT_INGEST_KEY AND DEFINED ENV{ITF_DEFAULT_INGEST_KEY})
  set(ITF_DEFAULT_INGEST_KEY "$ENV{ITF_DEFAULT_INGEST_KEY}")
endif()
if(APPLE)
  enable_language(OBJCXX)
  set(CMAKE_OBJCXX_STANDARD 17)
  set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WIN32)
  if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Windows x64 and MSVC are required")
  endif()
  set(OBS_SOURCE_DIR "" CACHE PATH "OBS source checkout")
  set(OBS_INSTALL_DIR "C:/Program Files/obs-studio" CACHE PATH "Installed OBS")
  add_compile_options(/W4 /utf-8 /EHsc /Zc:__cplusplus /permissive-)
  add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
  set(QT_SDK "" CACHE PATH "OBS Qt 6 SDK")
  # C++/WinRT headers in the Windows SDK used by OBS require legacy
  # permissive parsing; both OCR translation units use them.
  set_source_files_properties(src/course.cpp src/finish_notice.cpp PROPERTIES COMPILE_OPTIONS "/permissive")
  add_library(rank-core STATIC src/image.cpp src/recognizer.cpp src/finish_notice.cpp src/course.cpp src/discord.cpp)
  target_include_directories(rank-core PUBLIC src)
  target_link_libraries(rank-core PUBLIC windowscodecs ole32 winhttp advapi32 windowsapp)
elseif(APPLE)
  add_compile_options(-Wall -Wextra)
  add_library(rank-core STATIC src/image.cpp src/image_mac.mm src/recognizer.cpp src/finish_notice.cpp src/course.cpp src/course_mac.mm src/discord_mac.mm)
  target_include_directories(rank-core PUBLIC src)
  target_compile_options(rank-core PRIVATE "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
  target_link_libraries(rank-core PUBLIC
    "-framework Foundation"
    "-framework CoreGraphics"
    "-framework ImageIO"
    "-framework Vision"
    "-framework Security"
  )
endif()

add_executable(rank-tool src/tool.cpp)
target_link_libraries(rank-tool PRIVATE rank-core)
if(ITF_DEFAULT_INGEST_KEY)
  target_compile_definitions(rank-core PUBLIC "ITF_DEFAULT_INGEST_KEY=\"${ITF_DEFAULT_INGEST_KEY}\"")
endif()
enable_testing()
add_test(NAME core COMMAND rank-tool --self-test)

if(WIN32 AND OBS_SOURCE_DIR)
  if(NOT EXISTS "${CMAKE_CURRENT_BINARY_DIR}/obs.lib")
    message(FATAL_ERROR "Run build.ps1 to generate the OBS import library first")
  endif()
  add_library(obs-import INTERFACE)
  target_include_directories(obs-import INTERFACE "${OBS_SOURCE_DIR}/libobs")
  target_link_libraries(obs-import INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/obs.lib")
  add_library(mk-rank-sender MODULE src/plugin.cpp src/dock.cpp)
  target_link_libraries(mk-rank-sender PRIVATE rank-core obs-import)
  target_include_directories(mk-rank-sender PRIVATE "${OBS_SOURCE_DIR}/UI/obs-frontend-api" "${QT_SDK}/include" "${QT_SDK}/include/QtCore" "${QT_SDK}/include/QtGui" "${QT_SDK}/include/QtWidgets")
  target_compile_definitions(mk-rank-sender PRIVATE QT_NO_DEBUG QT_WIDGETS_LIB QT_GUI_LIB QT_CORE_LIB)
  target_link_libraries(mk-rank-sender PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/obs-frontend-api.lib" "${QT_SDK}/lib/Qt6Widgets.lib" "${QT_SDK}/lib/Qt6Gui.lib" "${QT_SDK}/lib/Qt6Core.lib")
  add_executable(dock-check src/dock-check.cpp)
  target_include_directories(dock-check PRIVATE "${QT_SDK}/include" "${QT_SDK}/include/QtCore" "${QT_SDK}/include/QtGui" "${QT_SDK}/include/QtWidgets")
  target_compile_definitions(dock-check PRIVATE QT_NO_DEBUG QT_WIDGETS_LIB QT_GUI_LIB QT_CORE_LIB)
  target_link_libraries(dock-check PRIVATE rank-core obs-import "${QT_SDK}/lib/Qt6Widgets.lib" "${QT_SDK}/lib/Qt6Gui.lib" "${QT_SDK}/lib/Qt6Core.lib")
  add_executable(obs-smoke src/smoke.cpp)
  target_link_libraries(obs-smoke PRIVATE rank-core obs-import)
  add_executable(held-capture-check src/held-capture-check.cpp)
  target_link_libraries(held-capture-check PRIVATE rank-core obs-import)
elseif(APPLE)
  set(OBS_SOURCE_DIR "" CACHE PATH "OBS source checkout matching the target OBS release")
  set(OBS_INSTALL_DIR "/Applications/OBS.app" CACHE PATH "Installed OBS app bundle")
  set(QT_SDK "" CACHE PATH "Matching Qt 6 SDK prefix")
  if(QT_SDK)
    list(PREPEND CMAKE_PREFIX_PATH "${QT_SDK}")
  endif()
  find_package(Qt6 COMPONENTS Widgets Core Gui REQUIRED)
  find_library(LIBOBS_LIB NAMES obs libobs HINTS "${OBS_INSTALL_DIR}/Contents/Frameworks" REQUIRED)
  find_library(OBS_FRONTEND_LIB NAMES obs-frontend-api HINTS "${OBS_INSTALL_DIR}/Contents/Frameworks" REQUIRED)
  find_path(LIBOBS_INCLUDE_DIR obs.h HINTS "${OBS_SOURCE_DIR}/libobs" PATH_SUFFIXES libobs REQUIRED)
  find_path(OBS_FRONTEND_INCLUDE_DIR obs-frontend-api.h HINTS "${OBS_SOURCE_DIR}/UI/obs-frontend-api" "${OBS_SOURCE_DIR}/frontend/api" PATH_SUFFIXES obs-frontend-api REQUIRED)

  add_library(mk-rank-sender MODULE src/plugin.cpp src/dock.cpp)
  set_target_properties(mk-rank-sender PROPERTIES
    BUNDLE TRUE
    BUNDLE_EXTENSION "plugin"
    OUTPUT_NAME "mk-rank-sender"
    PREFIX ""
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in"
  )
  set_source_files_properties(data/templates.mkr PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  target_sources(mk-rank-sender PRIVATE data/templates.mkr)
  target_include_directories(mk-rank-sender PRIVATE ${LIBOBS_INCLUDE_DIR} ${OBS_FRONTEND_INCLUDE_DIR})
  target_link_libraries(mk-rank-sender PRIVATE rank-core ${LIBOBS_LIB} ${OBS_FRONTEND_LIB} Qt6::Widgets Qt6::Core Qt6::Gui)
  set_target_properties(mk-rank-sender PROPERTIES
    BUILD_RPATH "@executable_path/../Frameworks;${OBS_INSTALL_DIR}/Contents/Frameworks"
    INSTALL_RPATH "@executable_path/../Frameworks"
  )
endif()

