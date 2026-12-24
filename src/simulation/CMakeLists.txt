add_library(qucsse_simulation STATIC
    include/qucsse/simulation/ngspice_runner.h
    include/qucsse/simulation/simulation_engine.h
    src/simulation_dataset.cpp
    src/raw_file_parser.cpp
    src/ngspice_backend.cpp
    src/ngspice_runner.cpp
    src/simulation_engine.cpp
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
