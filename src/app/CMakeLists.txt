add_executable(qucs-se
    src/main.cpp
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

install(TARGETS qucs-se
    RUNTIME DESTINATION bin
)
