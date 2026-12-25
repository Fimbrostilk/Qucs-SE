cmake_minimum_required(VERSION 3.24)

project(QucsSE
    VERSION 0.2.0
    DESCRIPTION "Modern C++20/Qt6 circuit schematic, SPICE simulation, and symbolic analysis studio"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

option(QUCSSE_ENABLE_KF6 "Enable KDE Frameworks 6 integration (Kate + KIO/Dolphin)" ON)
option(QUCSSE_REQUIRE_KF6 "Fail configuration if QUCSSE_ENABLE_KF6 is ON and KF6 packages are missing" OFF)
option(QUCSSE_BUILD_TESTS "Build automated unit tests" ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets)
find_package(Qt6 6.5 QUIET COMPONENTS Svg)
if(Qt6Svg_FOUND)
    message(STATUS "Qucs-SE: Qt6::Svg found — vector SVG plot export ENABLED")
else()
    message(STATUS "Qucs-SE: Qt6::Svg not found — using built-in SVG fallback")
endif()

set(QUCSSE_HAVE_KF6 OFF)
if(QUCSSE_ENABLE_KF6)
    find_package(KF6TextEditor QUIET)
    find_package(KF6SyntaxHighlighting QUIET)
    find_package(KF6KIO QUIET)
    if(KF6TextEditor_FOUND AND KF6KIO_FOUND)
        set(QUCSSE_HAVE_KF6 ON)
        message(STATUS "Qucs-SE: KDE Frameworks 6 integration ENABLED (KF6TextEditor + KF6KIO)")
    elseif(QUCSSE_REQUIRE_KF6)
        message(FATAL_ERROR "Qucs-SE: QUCSSE_REQUIRE_KF6 is ON, but KF6TextEditor and/or KF6KIO were not found.")
    else()
        message(STATUS "Qucs-SE: KF6TextEditor/KF6KIO not found; building with portable Qt 6 fallbacks.")
    endif()
else()
    message(STATUS "Qucs-SE: KDE Frameworks 6 integration DISABLED (portable Qt 6 build)")
endif()

add_library(qucsse_warnings INTERFACE)
if(MSVC)
    target_compile_options(qucsse_warnings INTERFACE /W4 /utf-8)
else()
    target_compile_options(qucsse_warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

add_subdirectory(src/core)
add_subdirectory(src/simulation)
add_subdirectory(src/schematic)
add_subdirectory(src/plotting)
add_subdirectory(src/integrations)
add_subdirectory(src/app)

if(QUCSSE_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
    add_subdirectory(tests)
endif()
