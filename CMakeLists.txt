cmake_minimum_required(VERSION 3.21)
project(katib VERSION 0.2.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
# The large resource file does not link with a shared Qt otherwise.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MINGW)
  add_link_options(-static) # Windows does not have the libraries of the compiler
endif()
find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets)
qt_standard_project_setup()

# Hunspell checks spelling. Its file reader is replaced by one that reads from memory.
file(GLOB hunspell third_party/hunspell/*.cxx)
add_library(hunspell STATIC ${hunspell})
target_include_directories(hunspell PUBLIC third_party/hunspell)
target_compile_definitions(hunspell PUBLIC HUNSPELL_STATIC)

qt_add_library(katib_core STATIC
  src/arabish.cpp src/arabish.h
  src/codelexer.cpp src/codelexer.h
  src/composer.cpp src/composer.h
  src/document.cpp src/document.h
  src/editor.cpp src/editor.h
  src/editorlayout.cpp src/editorlayout.h
  src/export.h src/exportdocx.cpp src/exporthtml.cpp src/exportpdf.cpp
  src/highlighter.cpp src/highlighter.h
  src/language.cpp src/language.h
  src/mainwindow.cpp src/mainwindow.h
  src/markdown.cpp src/markdown.h
  src/marks.cpp src/marks.h
  src/mathexport.cpp src/mathparse.cpp src/mathparse.h
  src/mathtext.cpp src/mathtext.h
  src/pagelayout.cpp src/pagelayout.h
  src/palette.cpp src/palette.h
  src/preview.cpp src/preview.h
  src/project.cpp src/project.h
  src/settings.cpp src/settings.h
  src/spelling.cpp src/spelling.h
  src/theme.cpp src/theme.h
  src/vim.cpp src/vimex.cpp src/vim.h
  src/vimtext.cpp src/vimtext.h
  third_party/md4c/md4c.c third_party/md4c/entity.c)
target_include_directories(katib_core PUBLIC src)
target_link_libraries(katib_core PUBLIC Qt6::Widgets PRIVATE hunspell)
qt_add_resources(katib_core icons PREFIX / BASE assets/icons FILES assets/icons/katib.png)
qt_add_resources(katib_core fonts PREFIX /fonts BASE third_party/fonts FILES
  third_party/fonts/IBMPlexSansArabic-Regular.ttf third_party/fonts/IBMPlexSansArabic-Bold.ttf
  third_party/fonts/JetBrainsMono-Regular.ttf third_party/fonts/JetBrainsMono-Bold.ttf
  third_party/fonts/STIXTwoMath.ttf
  OPTIONS --no-compress)
file(GLOB dictionaries third_party/dictionaries/*.aff third_party/dictionaries/*.dic)
qt_add_resources(katib_core dictionaries PREFIX / BASE third_party BIG_RESOURCES FILES
  ${dictionaries} third_party/words/ar.txt third_party/words/emoji.txt OPTIONS --compress 9 --threshold 0)
target_compile_definitions(katib_core PUBLIC KATIB_VERSION="${PROJECT_VERSION}"
  QT_NO_CAST_FROM_ASCII QT_NO_CAST_TO_ASCII)

qt_add_executable(katib WIN32 src/main.cpp)
target_link_libraries(katib PRIVATE katib_core)
if(WIN32)
  enable_language(RC)
  configure_file(packaging/katib.rc.in katib.rc @ONLY)
  target_sources(katib PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/katib.rc)
endif()

get_target_property(qt_type Qt6::Core TYPE)
if(qt_type STREQUAL "STATIC_LIBRARY") # a shared Qt finds its plugin for SVG images by itself
  find_package(Qt6 REQUIRED COMPONENTS Svg)
  target_link_libraries(katib_core PUBLIC Qt6::Svg)
endif()
if(qt_type STREQUAL "STATIC_LIBRARY" AND UNIX AND NOT APPLE)
  qt_import_plugins(katib INCLUDE Qt6::QXcbIntegrationPlugin Qt6::QOffscreenIntegrationPlugin
    Qt6::QWaylandIntegrationPlugin Qt6::QWaylandXdgShellIntegrationPlugin
    Qt6::QWaylandBradientDecorationPlugin Qt6::QXdgDesktopPortalThemePlugin
    Qt6::QComposePlatformInputContextPlugin Qt6::QIbusPlatformInputContextPlugin)
endif()
if(NOT MSVC)
  target_compile_options(katib_core PRIVATE -Wall -Wextra -ffunction-sections -fdata-sections)
  target_link_options(katib PRIVATE $<$<CONFIG:Release,MinSizeRel>:-Wl,--gc-sections,-s>)
endif()

find_package(Qt6 QUIET OPTIONAL_COMPONENTS Test)
if(TARGET Qt6::Test)
  enable_testing()
  foreach(t editor vim files window export language)
    qt_add_executable(test_${t} tests/test_${t}.cpp)
    target_link_libraries(test_${t} PRIVATE katib_core Qt6::Test)
    qt_import_plugins(test_${t} INCLUDE Qt6::QOffscreenIntegrationPlugin)
    target_compile_definitions(test_${t} PRIVATE TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests")
    add_test(NAME ${t} COMMAND test_${t})
    set_tests_properties(${t} PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen TIMEOUT 60)
  endforeach()
endif()

# Tools for measuring and checking, built by name.
foreach(t bench check_code check_arabish export fuzz_export fuzz_math make_words vimreplay)
  qt_add_executable(${t} EXCLUDE_FROM_ALL tests/${t}.cpp)
  target_link_libraries(${t} PRIVATE katib_core)
  qt_import_plugins(${t} INCLUDE Qt6::QOffscreenIntegrationPlugin)
endforeach()
