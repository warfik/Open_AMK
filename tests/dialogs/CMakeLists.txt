add_executable(OpenAMKDialogTests
    dialog_tests.cpp
    ../../src/gui/MainWindow.cpp
    ../../src/gui/TabManager.cpp
    ../../src/gui/Playback.cpp
    ../../src/gui/ToolsDialogs.cpp
    ../../src/gui/Transfer.cpp
    ../../src/gui/Dialogs.cpp
    ../../src/gui/Icons.cpp
    ../../src/gui/Picture.cpp
    ../../src/gui/RecordEditor.cpp
)
target_link_libraries(OpenAMKDialogTests PRIVATE openamk_core Qt6::Widgets)
target_compile_definitions(OpenAMKDialogTests PRIVATE DEMO_DIR="${PROJECT_SOURCE_DIR}/examples")
qt_add_resources(OpenAMKDialogTests "test_guides"
    PREFIX "/" BASE "${PROJECT_SOURCE_DIR}"
    FILES "${PROJECT_SOURCE_DIR}/docs/smart-click-ru.md")
set_target_properties(OpenAMKDialogTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
add_test(NAME OpenAMKDialogs COMMAND OpenAMKDialogTests)
set_tests_properties(OpenAMKDialogs PROPERTIES TIMEOUT 120)
if(WIN32)
    # windeployqt normally deploys qwindows, while this test uses qoffscreen.
    set_tests_properties(OpenAMKDialogs PROPERTIES
        ENVIRONMENT "QT_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::Core>/../plugins")
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.22)
        set_tests_properties(OpenAMKDialogs PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
endif()
