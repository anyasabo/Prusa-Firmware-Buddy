set(FATFS_SRC ${CMAKE_SOURCE_DIR}/lib/Middlewares/Third_Party/FatFs/src)
set(FREERTOS_SRC ${CMAKE_SOURCE_DIR}/tests/stubs/FreeRTOS/Source)

# queue.c and list.c are here and not from freertos_stubs, so that the address sanitizer sees an
# access to a deleted mutex
add_executable(
  fatfs_tests volume_mutex_tests.cpp ${FATFS_SRC}/ff.c ${FATFS_SRC}/ffsystem.c
              ${FATFS_SRC}/ffunicode.c ${FREERTOS_SRC}/queue.c ${FREERTOS_SRC}/list.c
  )
# The stub directory comes first: it has cmsis_os.h for the host
target_include_directories(
  fatfs_tests BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/stub ${CMAKE_SOURCE_DIR}/include
                             ${FATFS_SRC}
  )
target_link_libraries(fatfs_tests freertos_stubs)
target_compile_options(fatfs_tests PRIVATE -fsanitize=address -fno-omit-frame-pointer)
target_link_options(fatfs_tests PRIVATE -fsanitize=address)
add_catch_test(fatfs_tests)
