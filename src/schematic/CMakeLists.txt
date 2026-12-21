add_library(qucsse_schematic STATIC
    include/qucsse/schematic/schematic_canvas.h
    src/schematic_canvas.cpp
)

add_library(qucsse::schematic ALIAS qucsse_schematic)

target_include_directories(qucsse_schematic
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(qucsse_schematic
    PUBLIC
        qucsse::core
        Qt6::Widgets
    PRIVATE
        qucsse_warnings
)
