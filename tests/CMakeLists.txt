add_executable(test_core test_core.cpp)
target_compile_definitions(test_core
    PRIVATE
        QUCSSE_SOURCE_EXAMPLES_DIR="${CMAKE_SOURCE_DIR}/examples"
)
target_link_libraries(test_core
    PRIVATE
        qucsse::core
        Qt6::Test
        qucsse_warnings
)
add_test(NAME qucsse_test_core COMMAND test_core)

add_executable(test_simulation test_simulation.cpp)
target_link_libraries(test_simulation
    PRIVATE
        qucsse::simulation
        Qt6::Test
        qucsse_warnings
)
add_test(NAME qucsse_test_simulation COMMAND test_simulation)

add_executable(test_plotting test_plotting.cpp)
target_link_libraries(test_plotting
    PRIVATE
        qucsse::plotting
        Qt6::Test
        qucsse_warnings
)
add_test(NAME qucsse_test_plotting COMMAND test_plotting)

add_executable(test_schematic test_schematic.cpp)
target_link_libraries(test_schematic
    PRIVATE
        qucsse::schematic
        Qt6::Test
        qucsse_warnings
)
add_test(NAME qucsse_test_schematic COMMAND test_schematic)

add_executable(test_integrations test_integrations.cpp)
target_link_libraries(test_integrations
    PRIVATE
        qucsse::integrations
        Qt6::Test
        qucsse_warnings
)
add_test(NAME qucsse_test_integrations COMMAND test_integrations)

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(
        NAME qucsse_test_python_bridge
        COMMAND ${Python3_EXECUTABLE} -m unittest discover -s ${CMAKE_CURRENT_SOURCE_DIR} -p "test_python_bridge.py" -v
    )
endif()
