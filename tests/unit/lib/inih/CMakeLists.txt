add_executable(inih_tests inih_tests.cpp)
target_link_libraries(inih_tests inih::inih)
add_catch_test(inih_tests)
