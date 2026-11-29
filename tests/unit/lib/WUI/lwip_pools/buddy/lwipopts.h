// lwIP options for the lwip_pools host test. The file is buddy/lwipopts.h because the vendored
// lwip/opt.h includes <buddy/lwipopts.h>. The test dir comes before include/ of the firmware, so
// this file is used, and <buddy/lwippools.h> comes from include/ (the heap pools of the firmware).
//
// The options marked "Buddy" are the ones of include/buddy/lwipopts.h that change how the printer
// answers a fragmented echo request: Ethernet, ARP, IPv4 with reassembly and fragmentation, ICMP,
// and the lwIP heap from pools. The host values: NO_SYS, 8-byte alignment, statistics on. On the
// 64-bit host, struct pbuf is larger than on the printer, so the sizes of the allocations are not
// exactly the same.
#pragma once

#include <stdint.h>

#define NO_SYS                1
#define LWIP_TIMERS           1
#define SYS_LIGHTWEIGHT_PROT  0
#define LWIP_NETCONN          0
#define LWIP_SOCKET           0
#define LWIP_IPV4             1
#define LWIP_IPV6             0
#define LWIP_TCP              0
#define LWIP_UDP              0
#define LWIP_RAW              0
#define LWIP_DHCP             0
#define LWIP_DNS              0
#define LWIP_IGMP             0
#define LWIP_ALTCP            0
#define LWIP_ICMP             1 // Buddy (lwIP default)
#define LWIP_ARP              1 // Buddy (lwIP default)
#define LWIP_ETHERNET         1 // Buddy
#define IP_REASSEMBLY         1 // Buddy (lwIP default)
#define IP_FRAG               1 // Buddy (lwIP default)
#define IP_REASS_MAX_PBUFS    15 // Buddy
#define PBUF_POOL_SIZE        0 // Buddy: the RX path has its own pbufs
#define MEM_LIBC_MALLOC       0 // Buddy
#define MEMP_MEM_MALLOC       0
#define MEM_USE_POOLS         1 // Buddy
#define MEMP_USE_CUSTOM_POOLS 1 // Buddy
#define MEM_ALIGNMENT         8
#define CHECKSUM_GEN_IP       1 // Buddy
#define CHECKSUM_GEN_ICMP     1 // Buddy
#define CHECKSUM_CHECK_IP     1 // Buddy
#define CHECKSUM_CHECK_ICMP   1 // Buddy
#define LWIP_STATS            1
#define MEM_STATS             1
#define MEMP_STATS            1
#define LWIP_STATS_DISPLAY    0
