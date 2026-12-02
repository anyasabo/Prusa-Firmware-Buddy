# The real status_renderer.cpp (GET /api/v1/status) with the stub headers in stub/. Two targets:
# HAS_CHAMBER_API on (XL, CORE One, CORE One L) and off (the other printers). The option directory
# and stub/ come first, so their headers win over the real and the generated headers.
foreach(variant IN ITEMS on off)
  if(variant STREQUAL "on")
    set(target status_renderer_tests)
  else()
    set(target status_renderer_no_chamber_tests)
  endif()
  add_executable(
    ${target}
    ${CMAKE_SOURCE_DIR}/lib/WUI/nhttp/status_renderer.cpp
    ${CMAKE_SOURCE_DIR}/src/common/segmented_json.cpp
    ${CMAKE_SOURCE_DIR}/src/common/json_encode.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/status_renderer_tests.cpp
    )
  target_include_directories(
    ${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/${variant} ${CMAKE_CURRENT_SOURCE_DIR}/stub
                      ${CMAKE_SOURCE_DIR}/lib/WUI/nhttp ${CMAKE_SOURCE_DIR}/src/common
    )
  add_catch_test(${target})
endforeach()
