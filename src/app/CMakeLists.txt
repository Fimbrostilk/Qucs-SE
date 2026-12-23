add_executable(qucs-se
    src/main.cpp
    src/tool_dock_widget.h
    src/tool_dock_widget.cpp
    src/component_palette_widget.h
    src/component_palette_widget.cpp
    src/component_properties_dialog.h
    src/component_properties_dialog.cpp
    src/code_block_properties_dialog.h
    src/code_block_properties_dialog.cpp
    src/result_table_properties_dialog.h
    src/result_table_properties_dialog.cpp
    src/preferences_dialog.h
    src/preferences_dialog.cpp
    src/property_inspector_widget.h
    src/property_inspector_widget.cpp
    src/simulation_panel_widget.h
    src/simulation_panel_widget.cpp
    src/subckt_wizard_dialog.h
    src/subckt_wizard_dialog.cpp
    src/symbol_editor_dialog.h
    src/symbol_editor_dialog.cpp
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
        QUCSSE_SOURCE_TOOLS_DIR="${CMAKE_SOURCE_DIR}/tools"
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

install(FILES ${CMAKE_SOURCE_DIR}/tools/circuitikz_extract.py
    DESTINATION share/qucs-se/tools
)
