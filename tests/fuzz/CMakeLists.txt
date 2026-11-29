# Fuzz harnesses for host-testable firmware parsers. Added from tests/unit/CMakeLists.txt so the
# harnesses compile with the same defines, include paths and stubs as the unit tests.
#
# Two flavours from the same sources (each harness defines LLVMFuzzerTestOneInput): BUDDY_FUZZ=ON
# (Clang): libFuzzer engine, or $LIB_FUZZING_ENGINE (OSS-Fuzz/ClusterFuzzLite). Configure the whole
# tree with -fsanitize=fuzzer-no-link,address,undefined so the code under test is
# coverage-instrumented (see tests/fuzz/README.md). BUDDY_FUZZ=OFF (default, any compiler): each
# harness links replay_main.cpp and ctest replays its checked-in corpus, so seeds and fixed-bug
# reproducers act as regression tests.
option(BUDDY_FUZZ "Build fuzz harnesses with libFuzzer (Clang only)" OFF)

if(BUDDY_FUZZ)
  if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "BUDDY_FUZZ requires Clang (libFuzzer)")
  endif()
  if(DEFINED ENV{LIB_FUZZING_ENGINE})
    set(BUDDY_FUZZ_ENGINE "$ENV{LIB_FUZZING_ENGINE}")
  else()
    set(BUDDY_FUZZ_ENGINE "-fsanitize=fuzzer")
  endif()
else()
  add_library(fuzz_replay_main STATIC ${CMAKE_CURRENT_SOURCE_DIR}/replay_main.cpp)
endif()

# buddy_add_fuzzer(<name> SOURCES ... [LIBS ...] [INCLUDES ...]) The corpus is
# tests/fuzz/corpus/<name>; a dictionary tests/fuzz/<name>.dict is copied next to the binary when
# present.
function(buddy_add_fuzzer name)
  cmake_parse_arguments(FZ "" "" "SOURCES;LIBS;INCLUDES" ${ARGN})
  set(target fuzz_${name})
  add_executable(${target} ${FZ_SOURCES})
  target_link_libraries(${target} PRIVATE ${FZ_LIBS})
  target_include_directories(${target} PRIVATE ${FZ_INCLUDES})
  set(corpus ${CMAKE_CURRENT_SOURCE_DIR}/corpus/${name})
  if(BUDDY_FUZZ)
    target_link_options(${target} PRIVATE ${BUDDY_FUZZ_ENGINE})
    add_test(NAME ${target} COMMAND ${target} -runs=0 ${corpus})
  else()
    target_link_libraries(${target} PRIVATE fuzz_replay_main)
    add_test(NAME ${target} COMMAND ${target} ${corpus})
  endif()
  # UBSan reports are recoverable by default; make them fail the replay like any other crash.
  set_tests_properties(
    ${target} PROPERTIES LABELS fuzz WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR} ENVIRONMENT
                         "UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1"
    )
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${name}.dict)
    configure_file(
      ${CMAKE_CURRENT_SOURCE_DIR}/${name}.dict ${CMAKE_CURRENT_BINARY_DIR}/${name}.dict COPYONLY
      )
  endif()
  add_dependencies(tests ${target})
endfunction()

# PrusaLink request paths (PFB-006 was here). Pure function, very fast.
buddy_add_fuzzer(
  url_decode
  SOURCES
  url_decode.cpp
  ${CMAKE_SOURCE_DIR}/src/common/http/url_decode.cpp
  ${CMAKE_SOURCE_DIR}/src/common/str_utils.cpp
  # Coverage instrumentation keeps str_utils' unused RectTextLayout alive; it needs this.
  ${CMAKE_SOURCE_DIR}/src/lang/string_view_utf8.cpp
  INCLUDES
  ${CMAKE_SOURCE_DIR}/src/common
  ${CMAKE_SOURCE_DIR}/src/lang
  )

# MeatPack decoding of .bgcode G-code blocks and serial input (PFB fix 0458dfc17 was here).
buddy_add_fuzzer(
  meatpack SOURCES meatpack.cpp ${CMAKE_SOURCE_DIR}/src/common/gcode/meatpack.cpp INCLUDES
  ${CMAKE_SOURCE_DIR}/src/common/gcode
  )

# Plain and binary G-code files from USB / PrusaLink upload / Connect: block walking, heatshrink,
# MeatPack, metadata, thumbnails, encrypted-file handling. Reuses the reader unit test's objects.
buddy_add_fuzzer(bgcode_reader SOURCES bgcode_reader.cpp LIBS gcode_reader_test_base)
# The reader loads the test printer key from the working directory to decrypt encrypted seeds.
file(COPY ${CMAKE_SOURCE_DIR}/tests/unit/common/gcode/reader/printer_private_key.der
     DESTINATION ${CMAKE_CURRENT_BINARY_DIR}
     )

# buddy_add_fuzzer_from_test(<name> TEST <unit-test target> DROP <test .cpp files> SOURCES
# <harness>) Builds a fuzzer from an existing unit-test target: same sources (minus the Catch2 test
# files named in DROP), include paths, definitions, libraries and generator dependencies, so harness
# builds keep working as the tests evolve.
function(buddy_add_fuzzer_from_test name)
  cmake_parse_arguments(FZ "" "TEST" "DROP;SOURCES" ${ARGN})
  get_target_property(test_dir ${FZ_TEST} SOURCE_DIR)
  get_target_property(test_bin_dir ${FZ_TEST} BINARY_DIR)
  get_target_property(srcs ${FZ_TEST} SOURCES)
  set(kept)
  foreach(src IN LISTS srcs)
    if(NOT IS_ABSOLUTE ${src})
      set(src ${test_dir}/${src})
    endif()
    # Drop the test's own Catch2 files, however the test listed them (relative or absolute).
    get_filename_component(base ${src} NAME)
    get_filename_component(dir ${src} DIRECTORY)
    if(base IN_LIST FZ_DROP AND dir STREQUAL test_dir)
      continue()
    endif()
    if(src MATCHES "^${test_bin_dir}/")
      set_source_files_properties(${src} PROPERTIES GENERATED TRUE)
    endif()
    list(APPEND kept ${src})
  endforeach()
  buddy_add_fuzzer(${name} SOURCES ${FZ_SOURCES} ${kept})
  foreach(prop INCLUDE_DIRECTORIES COMPILE_DEFINITIONS COMPILE_OPTIONS)
    get_target_property(val ${FZ_TEST} ${prop})
    if(val)
      set_property(
        TARGET fuzz_${name}
        APPEND
        PROPERTY ${prop} ${val}
        )
    endif()
  endforeach()
  get_target_property(libs ${FZ_TEST} LINK_LIBRARIES)
  list(FILTER libs EXCLUDE REGEX "^(catch_main|Catch2::Catch2.*)$")
  target_link_libraries(fuzz_${name} PRIVATE ${libs})
  get_target_property(deps ${FZ_TEST} MANUALLY_ADDED_DEPENDENCIES)
  if(deps)
    add_dependencies(fuzz_${name} ${deps})
  endif()
endfunction()

# Connect server commands (JSON via jsmn + json::search) and plain G-code commands. PFB-008
# (SEND_FILE_INFO) and PFB-014 were in the Connect command path.
buddy_add_fuzzer_from_test(
  connect_command
  TEST
  connect_tests
  DROP
  command.cpp
  printer.cpp
  render.cpp
  hostname.cpp
  SOURCES
  connect_command.cpp
  )

# E2EE identity block of encrypted .bgcode files (from Connect or USB), parsed before any signature
# check. PFB-002 / PFB-011 were in the E2EE path.
buddy_add_fuzzer_from_test(
  e2ee_identity
  TEST
  decryptor_tests
  DROP
  decryptor.cpp
  identity_block.cpp
  key_tests.cpp
  generate_key_helper.cpp
  SOURCES
  e2ee_identity.cpp
  )

# G-code line parser used for every line the printer executes (GCodeParser2: options, quoted
# strings, escapes, numeric conversions). PFB-005 was a %16s in G-code argument handling.
buddy_add_fuzzer_from_test(
  gcode_parser
  TEST
  gcode_parser_tests
  DROP
  gcode_parser_tests.cpp
  SOURCES
  gcode_parser.cpp
  )

# The Marlin G-code parser and the value accessors that the G-code handlers use. Each line that the
# printer executes goes through it (GC-1: a read past the end of an empty line).
buddy_add_fuzzer(marlin_parser SOURCES marlin_parser.cpp LIBS marlin_gcode_parser)

# Motion core (precise_stepping, input_shaper, pressure_advance) against Klipper's step generation.
# Not untrusted input: the oracle finds wrong steps, not only crashes. The library has the real
# motion sources, the stubs and Klipper (tests/unit/lib/Marlin/motion_klipper_diff).
buddy_add_fuzzer(motion_klipper SOURCES motion_klipper.cpp LIBS motion_diff_pipeline)

# lwIP IPv4 + TCP input with Buddy's TCP settings and the out-of-order queue limits
# (lib/WUI/ooseq_limit.cpp). Any host on the LAN can send these packets. An lwIP assert is a BSOD on
# the printer, so the harness treats it as a crash.
buddy_add_fuzzer_from_test(
  lwip_tcp_input
  TEST
  ooseq_tcp_tests
  DROP
  ooseq_tcp_test.cpp
  SOURCES
  lwip_tcp_input.cpp
  )
# A fixed initial sequence number: lwIP's default ISN grows with each connection and with the time,
# so a crash input would not reproduce alone.
target_compile_definitions(
  fuzz_lwip_tcp_input PRIVATE "LWIP_HOOK_TCP_ISN(local_ip,local_port,remote_ip,remote_port)=6510u"
  )

# lwIP receive path from the Ethernet frame up: ARP, IPv4 with reassembly, ICMP, IGMP, UDP, DHCP
# with the address conflict detection, and the mDNS responder (lib/WUI/mdns). Any host on the LAN
# can send these frames. TCP is off (lwip_tcp_input covers it). lwip_eth_input takes the pools from
# malloc (ASan sees each entry), lwip_eth_input_pools has the heap pools of the firmware.
set(BUDDY_LWIP_SRC ${CMAKE_SOURCE_DIR}/lib/Middlewares/Third_Party/LwIP/src)
foreach(name lwip_eth_input lwip_eth_input_pools)
  buddy_add_fuzzer(
    ${name}
    SOURCES
    lwip_eth_input.cpp
    ${BUDDY_LWIP_SRC}/core/def.c
    ${BUDDY_LWIP_SRC}/core/inet_chksum.c
    ${BUDDY_LWIP_SRC}/core/init.c
    ${BUDDY_LWIP_SRC}/core/ip.c
    ${BUDDY_LWIP_SRC}/core/ipv4/acd.c
    ${BUDDY_LWIP_SRC}/core/ipv4/dhcp.c
    ${BUDDY_LWIP_SRC}/core/ipv4/etharp.c
    ${BUDDY_LWIP_SRC}/core/ipv4/icmp.c
    ${BUDDY_LWIP_SRC}/core/ipv4/igmp.c
    ${BUDDY_LWIP_SRC}/core/ipv4/ip4.c
    ${BUDDY_LWIP_SRC}/core/ipv4/ip4_addr.c
    ${BUDDY_LWIP_SRC}/core/ipv4/ip4_frag.c
    ${BUDDY_LWIP_SRC}/core/mem.c
    ${BUDDY_LWIP_SRC}/core/memp.c
    ${BUDDY_LWIP_SRC}/core/netif.c
    ${BUDDY_LWIP_SRC}/core/pbuf.c
    ${BUDDY_LWIP_SRC}/core/raw.c
    ${BUDDY_LWIP_SRC}/core/stats.c
    ${BUDDY_LWIP_SRC}/core/timeouts.c
    ${BUDDY_LWIP_SRC}/core/udp.c
    ${BUDDY_LWIP_SRC}/netif/ethernet.c
    ${CMAKE_SOURCE_DIR}/lib/WUI/mdns/mdns.c
    ${CMAKE_SOURCE_DIR}/lib/WUI/mdns/mdns_domain.c
    ${CMAKE_SOURCE_DIR}/lib/WUI/mdns/mdns_out.c
    INCLUDES
    ${CMAKE_CURRENT_SOURCE_DIR}/lwip_eth
    ${BUDDY_LWIP_SRC}/include
    ${CMAKE_SOURCE_DIR}/lib/WUI/mdns
    )
  # As the firmware build (GCC 15 and later default to C23): the mDNS copy uses the static_assert
  # keyword.
  set_target_properties(fuzz_${name} PROPERTIES C_STANDARD 23)
endforeach()
target_compile_definitions(fuzz_lwip_eth_input_pools PRIVATE BUDDY_FUZZ_LWIP_POOLS=1)
# The mDNS copy asserts that its host struct fits the 128-byte pool of the 32-bit firmware. The
# pointers of the 64-bit host make it larger, so remove that check in this build (an option, because
# COMPILE_DEFINITIONS does not take a function-like macro).
set_source_files_properties(
  ${CMAKE_SOURCE_DIR}/lib/WUI/mdns/mdns.c PROPERTIES COMPILE_OPTIONS "-Dstatic_assert(...)="
  )
# inih with the firmware configuration (lib/AddInih.cmake). The printer parses
# prusa_printer_settings.ini from the USB drive with it (network, Wi-Fi and Prusa Connect settings).
buddy_add_fuzzer(inih SOURCES inih.cpp LIBS inih::inih)
# littlefs with the firmware geometry (/system on the W25X NOR flash, /internal on the MT29F NAND
# flash): random operations and a power loss at a random write, compared with a model.
buddy_add_fuzzer(
  littlefs_ops SOURCES littlefs_ops.c INCLUDES
  ${CMAKE_SOURCE_DIR}/lib/Middlewares/Third_Party/littlefs
  )
