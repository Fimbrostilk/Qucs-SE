add_executable(test_core test_core.cpp)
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
