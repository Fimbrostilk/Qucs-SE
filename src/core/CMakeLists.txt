add_library(qucsse_core STATIC
    src/version.cpp
    src/symbol_definition.cpp
    src/subckt_parser.cpp
    src/symbol_library.cpp
    src/schematic_document.cpp
    src/schematic_serializer.cpp
    src/notebook_serializer.cpp
    src/netlist_generator.cpp
)

add_library(qucsse::core ALIAS qucsse_core)

target_include_directories(qucsse_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_definitions(qucsse_core
    PRIVATE
        QUCSSE_VERSION_STR="${QUCSSE_DISPLAY_VERSION}"
        QUCSSE_SOURCE_SYMBOLS_DIR="${CMAKE_SOURCE_DIR}/symbols"
)

target_link_libraries(qucsse_core
    PUBLIC
        Qt6::Core
    PRIVATE
        qucsse_warnings
)
