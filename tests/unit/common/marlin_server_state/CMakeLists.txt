add_executable(marlin_server_state_tests marlin_server_state_tests.cpp)
target_include_directories(
  marlin_server_state_tests PUBLIC ${CMAKE_SOURCE_DIR}/src/common/marlin_server_types
                                   ${CMAKE_BINARY_DIR}/include
  )
add_catch_test(marlin_server_state_tests)
