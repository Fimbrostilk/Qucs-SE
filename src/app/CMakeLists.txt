add_executable(qucs-se
    src/main.cpp
    src/app_theme.h
    src/app_theme.cpp
    src/tool_dock_widget.h
    src/tool_dock_widget.cpp
    src/scroll_fade_overlay.h
    src/scroll_fade_overlay.cpp
    src/component_palette_widget.h
    src/component_palette_widget.cpp
    src/component_properties_dialog.h
    src/component_properties_dialog.cpp
    src/code_block_properties_dialog.h
    src/code_block_properties_dialog.cpp
    src/result_table_properties_dialog.h
    src/result_table_properties_dialog.cpp
    src/display_card_properties_dialog.h
    src/display_card_properties_dialog.cpp
    src/tex_block_dialog.h
    src/tex_block_dialog.cpp
    src/save_modified_dialog.h
    src/save_modified_dialog.cpp
    src/preferences_appearance_widgets.h
    src/preferences_appearance_widgets.cpp
    src/preferences_dialog.h
    src/preferences_dialog.cpp
    src/property_inspector_widget.h
    src/property_inspector_widget.cpp
    src/svg_preview_canvas.h
    src/output_panel_widget.h
    src/output_panel_widget.cpp
    src/notebook_cell_card.h
    src/notebook_cell_card.cpp
    src/notebook_widget.h
    src/notebook_widget.cpp
    src/circuitikz_export_dialog.h
    src/circuitikz_export_dialog.cpp
    src/subckt_wizard_dialog.h
    src/subckt_wizard_dialog.cpp
    src/symbol_ui_helpers.h
    src/symbol_editor_canvas.h
    src/symbol_editor_canvas.cpp
    src/symbol_editor_dialog.h
    src/symbol_editor_dialog.cpp
    src/main_window.h
    src/main_window.cpp
    src/main_window_notebooks.cpp
    src/main_window_simulation.cpp
    src/main_window_preferences.cpp
    resources/app.qrc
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

if(WIN32)
    target_sources(qucs-se PRIVATE resources/app_win32.rc)
    set_target_properties(qucs-se PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

if(Qt6Svg_FOUND)
    target_link_libraries(qucs-se PRIVATE Qt6::Svg)
endif()

if(WIN32)
    install(TARGETS qucs-se
        RUNTIME DESTINATION .
    )
    install(DIRECTORY ${CMAKE_SOURCE_DIR}/symbols
        DESTINATION .
    )
    install(DIRECTORY ${CMAKE_SOURCE_DIR}/examples
        DESTINATION .
    )
    install(DIRECTORY ${CMAKE_SOURCE_DIR}/python
        DESTINATION .
        PATTERN "__pycache__" EXCLUDE
        PATTERN "*.pyc" EXCLUDE
    )
    install(FILES ${CMAKE_SOURCE_DIR}/tools/circuitikz_extract.py
        DESTINATION tools
    )
else()
    install(TARGETS qucs-se
        RUNTIME DESTINATION bin
    )
    install(DIRECTORY ${CMAKE_SOURCE_DIR}/symbols
        DESTINATION share/qucs-se
    )
    install(DIRECTORY ${CMAKE_SOURCE_DIR}/examples
        DESTINATION share/qucs-se
    )
    install(DIRECTORY ${CMAKE_SOURCE_DIR}/python
        DESTINATION share/qucs-se
        PATTERN "__pycache__" EXCLUDE
        PATTERN "*.pyc" EXCLUDE
    )
    install(FILES ${CMAKE_SOURCE_DIR}/tools/circuitikz_extract.py
        DESTINATION share/qucs-se/tools
    )
    install(FILES ${CMAKE_SOURCE_DIR}/assets/icons/qucs-se.svg
        DESTINATION share/icons/hicolor/scalable/apps
    )
    install(FILES ${CMAKE_SOURCE_DIR}/assets/qucs-se.desktop
        DESTINATION share/applications
    )
endif()
