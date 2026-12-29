add_library(qucsse_schematic STATIC
    include/qucsse/schematic/code_syntax_highlighter.h
    include/qucsse/schematic/schematic_appearance.h
    include/qucsse/schematic/symbol_renderer.h
    include/qucsse/schematic/schematic_canvas.h
    src/symbol_renderer.cpp
    src/schematic_items.h
    src/schematic_items_internal.h
    src/schematic_circuit_items.cpp
    src/schematic_card_items.cpp
    src/undo_commands.h
    src/undo_commands.cpp
    src/schematic_canvas.cpp
    src/schematic_canvas_interaction.cpp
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
        qucsse::simulation
        qucsse::plotting
        Qt6::Widgets
    PRIVATE
        qucsse_warnings
)

if(Qt6Svg_FOUND)
    target_link_libraries(qucsse_schematic PRIVATE Qt6::Svg)
endif()
