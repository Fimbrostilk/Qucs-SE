add_library(qucsse_core STATIC
    src/version.cpp
    src/schematic_document.cpp
)

add_library(qucsse::core ALIAS qucsse_core)

target_include_directories(qucsse_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_definitions(qucsse_core
    PRIVATE
        QUCSSE_VERSION_STR="${PROJECT_VERSION}"
)

target_link_libraries(qucsse_core
    PUBLIC
        Qt6::Core
    PRIVATE
        qucsse_warnings
)
