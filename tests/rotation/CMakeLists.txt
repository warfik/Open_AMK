add_executable(OpenAMKRotationTests rotation_tests.cpp)
target_link_libraries(OpenAMKRotationTests PRIVATE openamk_core)
set_target_properties(OpenAMKRotationTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
add_test(NAME OpenAMKRotation COMMAND OpenAMKRotationTests)
set_tests_properties(OpenAMKRotation PROPERTIES TIMEOUT 60)
if(WIN32 AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.22)
    set_tests_properties(OpenAMKRotation PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endif()
