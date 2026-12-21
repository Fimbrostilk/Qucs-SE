add_library(qucsse_simulation STATIC
    src/ngspice_backend.cpp
)

add_library(qucsse::simulation ALIAS qucsse_simulation)

target_include_directories(qucsse_simulation
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(qucsse_simulation
    PUBLIC
        qucsse::core
        Qt6::Core
    PRIVATE
        qucsse_warnings
)
