add_executable(qucs-se
    src/main.cpp
    src/tool_dock_widget.h
    src/tool_dock_widget.cpp
    src/component_palette_widget.h
    src/component_palette_widget.cpp
    src/component_properties_dialog.h
    src/component_properties_dialog.cpp
    src/preferences_dialog.h
    src/preferences_dialog.cpp
    src/property_inspector_widget.h
    src/property_inspector_widget.cpp
    src/simulation_panel_widget.h
    src/simulation_panel_widget.cpp
    src/main_window.h
    src/main_window.cpp
)

target_link_libraries(qucs-se
    PRIVATE
        qucsse::core
        qucsse::simulation
        qucsse::schematic
        qucsse::plotting
        qucsse::integrations
        Qt6::Widgets
        qucsse_warnings
)

target_compile_definitions(qucs-se
    PRIVATE
        QUCSSE_SOURCE_EXAMPLES_DIR="${CMAKE_SOURCE_DIR}/examples"
)

install(TARGETS qucs-se
    RUNTIME DESTINATION bin
)

install(DIRECTORY ${CMAKE_SOURCE_DIR}/symbols
    DESTINATION share/qucs-se
)

install(DIRECTORY ${CMAKE_SOURCE_DIR}/examples
    DESTINATION share/qucs-se
)
