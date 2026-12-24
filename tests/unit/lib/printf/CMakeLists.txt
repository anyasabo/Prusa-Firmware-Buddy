add_executable(printf_tests ${CMAKE_SOURCE_DIR}/lib/printf/printf.c printf_tests.cpp)
target_include_directories(printf_tests PRIVATE ${CMAKE_SOURCE_DIR}/lib)
# A read past the end of a string argument does not change the output, only the sanitizer finds it
target_compile_options(printf_tests PRIVATE -fsanitize=address)
target_link_options(printf_tests PRIVATE -fsanitize=address)
add_catch_test(printf_tests)
