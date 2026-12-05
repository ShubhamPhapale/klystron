add_executable(tests test_main.cpp)
target_link_libraries(tests PRIVATE klystron_core)
add_test(NAME tests COMMAND tests)
