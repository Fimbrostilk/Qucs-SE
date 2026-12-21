add_library(qucsse_plotting STATIC
    include/qucsse/plotting/plot_workspace.h
    src/plot_workspace.cpp
)

add_library(qucsse::plotting ALIAS qucsse_plotting)

target_include_directories(qucsse_plotting
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(qucsse_plotting
    PUBLIC
        qucsse::core
        qucsse::simulation
        Qt6::Widgets
    PRIVATE
        qucsse_warnings
)
