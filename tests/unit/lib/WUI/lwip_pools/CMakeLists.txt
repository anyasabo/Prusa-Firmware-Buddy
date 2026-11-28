# Buddy's vendored lwIP receive path for ICMP (Ethernet, ARP, IPv4 with reassembly and
# fragmentation) on the host, with the heap pools of the firmware (include/buddy/lwippools.h).
set(LWIP_DIR ${CMAKE_SOURCE_DIR}/lib/Middlewares/Third_Party/LwIP/src)

add_executable(
  lwip_pools_tests
  ${LWIP_DIR}/core/def.c
  ${LWIP_DIR}/core/inet_chksum.c
  ${LWIP_DIR}/core/init.c
  ${LWIP_DIR}/core/ip.c
  ${LWIP_DIR}/core/ipv4/etharp.c
  ${LWIP_DIR}/core/ipv4/icmp.c
  ${LWIP_DIR}/core/ipv4/ip4.c
  ${LWIP_DIR}/core/ipv4/ip4_addr.c
  ${LWIP_DIR}/core/ipv4/ip4_frag.c
  ${LWIP_DIR}/core/mem.c
  ${LWIP_DIR}/core/memp.c
  ${LWIP_DIR}/core/netif.c
  ${LWIP_DIR}/core/pbuf.c
  ${LWIP_DIR}/core/stats.c
  ${LWIP_DIR}/core/timeouts.c
  ${LWIP_DIR}/netif/ethernet.c
  lwip_pools_test.cpp
  )

# The test dir comes first so its buddy/lwipopts.h, arch/cc.h and option/mdns.h win. The firmware
# include/ dir gives buddy/lwippools.h.
target_include_directories(lwip_pools_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${LWIP_DIR}/include)
target_include_directories(lwip_pools_tests AFTER PRIVATE ${CMAKE_SOURCE_DIR}/include)

add_catch_test(lwip_pools_tests)
