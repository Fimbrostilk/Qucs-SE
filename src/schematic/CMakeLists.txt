add_library(qucsse_schematic STATIC
    include/qucsse/schematic/symbol_renderer.h
    include/qucsse/schematic/schematic_canvas.h
    src/symbol_renderer.cpp
    src/schematic_items.h
    src/schematic_items.cpp
    src/undo_commands.h
    src/undo_commands.cpp
    src/schematic_canvas.cpp
)

add_library(qucsse::schematic ALIAS qucsse_schematic)

target_include_directories(qucsse_schematic
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(qucsse_schematic
    PUBLIC
        qucsse::core
        qucsse::plotting
        Qt6::Widgets
    PRIVATE
        qucsse_warnings
)

if(Qt6Svg_FOUND)
    target_link_libraries(qucsse_schematic PRIVATE Qt6::Svg)
    target_compile_definitions(qucsse_schematic PRIVATE QUCSSE_HAVE_QT_SVG=1)
endif()
