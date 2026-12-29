set(INTEGRATIONS_SOURCES
    include/qucsse/integrations/text_editor_host.h
    include/qucsse/integrations/code_cell_editor.h
    include/qucsse/integrations/file_browser_host.h
    include/qucsse/integrations/syntax_highlight_service.h
    include/qucsse/integrations/python_bridge.h
    src/editor_shared_helpers.h
    src/editor_shared_helpers.cpp
    src/portable_code_editor.h
    src/portable_code_editor.cpp
    src/code_cell_editor.cpp
    src/fallback_text_editor_host.h
    src/fallback_text_editor_host.cpp
    src/fallback_file_browser_host.h
    src/fallback_file_browser_host.cpp
    src/fallback_syntax_highlight_service.h
    src/fallback_syntax_highlight_service.cpp
    src/python_bridge.cpp
    src/integrations_factory.cpp
)

if(QUCSSE_HAVE_KF6_TEXTEDITOR)
    list(APPEND INTEGRATIONS_SOURCES
        src/ktexteditor_host.h
        src/ktexteditor_host.cpp
        src/kate_syntax_highlight_service.h
        src/kate_syntax_highlight_service.cpp
    )
endif()

if(QUCSSE_HAVE_KF6_KIO)
    list(APPEND INTEGRATIONS_SOURCES
        src/kio_file_browser_host.h
        src/kio_file_browser_host.cpp
    )
endif()

add_library(qucsse_integrations STATIC ${INTEGRATIONS_SOURCES})
add_library(qucsse::integrations ALIAS qucsse_integrations)

target_include_directories(qucsse_integrations
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(qucsse_integrations
    PUBLIC
        qucsse::core
        Qt6::Widgets
    PRIVATE
        qucsse_warnings
)

target_compile_definitions(qucsse_integrations
    PRIVATE
        QUCSSE_SOURCE_PYTHON_DIR="${CMAKE_SOURCE_DIR}/python"
)

if(QUCSSE_HAVE_KF6)
    target_compile_definitions(qucsse_integrations PUBLIC QUCSSE_HAVE_KF6=1)
endif()

if(QUCSSE_HAVE_KF6_TEXTEDITOR)
    target_compile_definitions(qucsse_integrations PUBLIC QUCSSE_HAVE_KF6_TEXTEDITOR=1)
    target_link_libraries(qucsse_integrations
        PRIVATE
            KF6::TextEditor
            KF6::SyntaxHighlighting
    )
endif()

if(QUCSSE_HAVE_KF6_KIO)
    target_compile_definitions(qucsse_integrations PUBLIC QUCSSE_HAVE_KF6_KIO=1)
    target_link_libraries(qucsse_integrations
        PRIVATE
            KF6::KIOFileWidgets
            KF6::KIOGui
    )
endif()
