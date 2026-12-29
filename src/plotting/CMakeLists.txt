add_library(qucsse_plotting STATIC
    include/qucsse/plotting/si_formatter.h
    include/qucsse/plotting/expression_engine.h
    include/qucsse/plotting/calculation_engine.h
    include/qucsse/plotting/fft_engine.h
    include/qucsse/plotting/trace_measurements.h
    include/qucsse/plotting/plot_model.h
    include/qucsse/plotting/plot_serializer.h
    include/qucsse/plotting/plot_renderer.h
    include/qucsse/plotting/plot_exporter.h
    include/qucsse/plotting/plot_canvas_widget.h
    include/qucsse/plotting/result_table_widget.h
    include/qucsse/plotting/plot_workspace.h
    src/si_formatter.cpp
    src/expression_engine.cpp
    src/calculation_engine.cpp
    src/fft_engine.cpp
    src/trace_measurements.cpp
    src/plot_model.cpp
    src/plot_serializer.cpp
    src/plot_renderer.cpp
    src/plot_renderer_polar_smith.cpp
    src/plot_exporter.cpp
    src/plot_canvas_widget.cpp
    src/result_table_widget.cpp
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

if(Qt6Svg_FOUND)
    target_compile_definitions(qucsse_plotting PUBLIC QUCSSE_HAVE_QT_SVG=1)
    target_link_libraries(qucsse_plotting PRIVATE Qt6::Svg)
endif()
