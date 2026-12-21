add_executable(OpenAMKTransferTests transfer_tests.cpp ../../src/gui/Transfer.cpp)
target_link_libraries(OpenAMKTransferTests PRIVATE openamk_core Qt6::Widgets)
set_target_properties(OpenAMKTransferTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
add_test(NAME OpenAMKTransfer COMMAND OpenAMKTransferTests)
set_tests_properties(OpenAMKTransfer PROPERTIES TIMEOUT 10)
if(WIN32 AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.22)
    set_tests_properties(OpenAMKTransfer PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endif()
