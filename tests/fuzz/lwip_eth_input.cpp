// lwIP receive path from the Ethernet frame up (ethernet_input -> ARP, IPv4 with reassembly, ICMP,
// IGMP, UDP, DHCP with the address conflict detection, and the mDNS responder of lib/WUI/mdns),
// with the options of tests/fuzz/lwip_eth/buddy/lwipopts.h. Any host on the LAN (or on the Wi-Fi)
// can send these frames.
//
// The first input byte selects the address mode and the interface. If bit 0 is set, the netif has a
// static address (192.168.1.50/24, as a printer with a static IP), else DHCP starts. If bit 1 is set,
// the netif is the Wi-Fi interface, else it is the Ethernet interface. The rest is a list of records:
// [ctl][len lo][len hi][len bytes]. The low 3 bits of ctl select what the harness puts in front:
//   0: nothing (a full Ethernet frame)
//   1: an Ethernet header with the ARP type (the bytes are the ARP packet, of any length)
//   2: an Ethernet header with the IPv4 type (the bytes are the IPv4 packet)
//   3: Ethernet, IPv4 and UDP headers from the DHCP server (port 67) to port 68, and the bytes are
//      a BOOTP message. The harness sets op, xid, chaddr and the magic cookie, so that the DHCP
//      client looks at the options
//   4: Ethernet, IPv4 and UDP headers from a host on the LAN to the mDNS group (port 5353)
//   5 to 7: as 2, but to the broadcast MAC address
// The harness cuts the record bytes, so that the frame with its headers is not longer than the
// longest frame of that interface: 1514 bytes on Ethernet, 10992 bytes on Wi-Fi.
// Bits 4 to 6 of ctl advance the time by that count of 500 ms steps after the record, and the
// timers run. At the end, the harness stops DHCP and mDNS, runs the timers for 60 s, removes the
// netif, and clears the timeout list. In the default build, the pools come from malloc, so that
// ASan can find a leaked pbuf, pool entry or timeout. The build with BUDDY_FUZZ_LWIP_POOLS
// (fuzz_lwip_eth_input_pools) has the heap pools and the timeout count of the firmware, so that
// the fuzzer reaches the paths for a full pool. The seed wifi-static-icmp-max has a Wi-Fi frame of
// the maximum length. Thus libFuzzer sets -max_len to its size, and the fuzzer makes frames of all
// lengths.

#include <lwip/acd.h>
#include <lwip/dhcp.h>
#include <lwip/etharp.h>
#include <lwip/init.h>
#include <lwip/ip4_frag.h>
#include <lwip/memp.h>
#include <lwip/netif.h>
#include <lwip/pbuf.h>
#include <lwip/prot/dhcp.h>
#include <lwip/prot/ethernet.h>
#include <lwip/prot/iana.h>
#include <lwip/prot/ip4.h>
#include <lwip/prot/udp.h>
#include <lwip/timeouts.h>
#include <netif/ethernet.h>

#include "mdns.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {

// The longest frame that the Ethernet RX path of the firmware gives to lwIP: an untagged Ethernet
// frame with a 1500-byte payload, without the FCS (the STM32 HAL removes it). lwIP drops VLAN-tagged
// frames (ETHARP_SUPPORT_VLAN is 0).
constexpr size_t ETH_MAX_FRAME_LEN = SIZEOF_ETH_HDR + 1500;
// The longest frame that the Wi-Fi RX path of the firmware gives to lwIP. lib/WUI/espif.cpp reads a
// 16-bit length from the ESP and does not compare it with the MTU. It calls pbuf_alloc_rx(), which
// gives one pbuf in the ring of lib/WUI/pbuf_rx.cpp. On the printer (32-bit ARM), the ring has
// 10 * (1024 + 4 + 20 + 4) + 500 = 11020 bytes. When the ring is empty, it has one free record of
// 11020 bytes. One allocation uses a 4-byte record header, the 4-byte size prefix and the 20-byte
// pbuf_custom. Thus the longest frame is 11020 - 28 = 10992 bytes. The rx_ring_cap of the upload
// experiment is 0 by default, and a cap only makes this limit lower. The ESP firmware can have a
// lower limit, but its source is not in this repository, so the harness does not use it.
constexpr size_t WIFI_MAX_FRAME_LEN = 11020 - 4 - 4 - 20;
constexpr u8_t OUR_MAC[ETH_HWADDR_LEN] = { 0x10, 0x9c, 0x70, 0x00, 0x00, 0x01 };
constexpr u8_t PEER_MAC[ETH_HWADDR_LEN] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x02 };
constexpr u8_t BROADCAST_MAC[ETH_HWADDR_LEN] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
constexpr u8_t MDNS_MAC[ETH_HWADDR_LEN] = { 0x01, 0x00, 0x5e, 0x00, 0x00, 0xfb };

u32_t now_ms = 0;
u32_t rand_state = 0;
netif nif;
char hostname[] = "prusa-core-one";

err_t linkoutput(netif *, pbuf *) {
    return ERR_OK; // the caller keeps the pbuf
}

err_t netif_init_fn(netif *n) {
    n->hwaddr_len = ETH_HWADDR_LEN;
    std::memcpy(n->hwaddr, OUR_MAC, ETH_HWADDR_LEN);
    n->mtu = 1500;
    n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET | NETIF_FLAG_IGMP;
    n->name[0] = 'e';
    n->name[1] = 'n';
    n->output = etharp_output;
    n->linkoutput = linkoutput;
    netif_set_hostname(n, hostname);
    return ERR_OK;
}

void run_timers(unsigned steps) {
    for (unsigned i = 0; i < steps; i++) {
        now_ms += 500;
        sys_check_timeouts();
    }
}

void clear_timeouts() {
    sys_timeo **list = sys_timeouts_get_next_timeout();
    while (*list != nullptr) {
        sys_timeo *t = *list;
        *list = t->next;
        memp_free(MEMP_SYS_TIMEOUT, t);
    }
}

void free_rx_pbuf(pbuf *p) {
    std::free(p); // the pbuf_custom is at the start of the block
}

u8_t *put_eth(u8_t *at, const u8_t *dst, u16_t type) {
    auto *eth = reinterpret_cast<eth_hdr *>(at);
    std::memcpy(eth->dest.addr, dst, ETH_HWADDR_LEN);
    std::memcpy(eth->src.addr, PEER_MAC, ETH_HWADDR_LEN);
    eth->type = lwip_htons(type);
    return at + SIZEOF_ETH_HDR;
}

u8_t *put_ip_udp(u8_t *at, u32_t src, u32_t dst, u16_t sport, u16_t dport, size_t payload_len) {
    auto *iph = reinterpret_cast<ip_hdr *>(at);
    std::memset(iph, 0, IP_HLEN);
    IPH_VHL_SET(iph, 4, IP_HLEN / 4);
    IPH_LEN_SET(iph, lwip_htons(static_cast<u16_t>(IP_HLEN + UDP_HLEN + payload_len)));
    IPH_TTL_SET(iph, 255);
    IPH_PROTO_SET(iph, IP_PROTO_UDP);
    iph->src.addr = src;
    iph->dest.addr = dst;
    auto *udph = reinterpret_cast<udp_hdr *>(at + IP_HLEN);
    udph->src = lwip_htons(sport);
    udph->dest = lwip_htons(dport);
    udph->len = lwip_htons(static_cast<u16_t>(UDP_HLEN + payload_len));
    udph->chksum = 0; // no UDP checksum
    return at + IP_HLEN + UDP_HLEN;
}

// The length of the headers that send_record() puts in front of the record bytes.
size_t header_len(u8_t ctl) {
    switch (ctl & 0x07) {
    case 0:
        return 0;
    case 3:
    case 4:
        return SIZEOF_ETH_HDR + IP_HLEN + UDP_HLEN;
    default:
        return SIZEOF_ETH_HDR;
    }
}

void send_record(u8_t ctl, const u8_t *data, size_t len, size_t max_frame_len) {
    u8_t frame[WIFI_MAX_FRAME_LEN];
    u8_t *at = frame;
    switch (ctl & 0x07) {
    case 0:
        break;
    case 1:
        at = put_eth(at, BROADCAST_MAC, ETHTYPE_ARP);
        break;
    case 2:
        at = put_eth(at, OUR_MAC, ETHTYPE_IP);
        break;
    case 3:
        at = put_eth(at, BROADCAST_MAC, ETHTYPE_IP);
        at = put_ip_udp(at, PP_HTONL(LWIP_MAKEU32(192, 168, 1, 1)), PP_HTONL(IPADDR_BROADCAST), LWIP_IANA_PORT_DHCP_SERVER, LWIP_IANA_PORT_DHCP_CLIENT, len);
        break;
    case 4:
        at = put_eth(at, MDNS_MAC, ETHTYPE_IP);
        at = put_ip_udp(at, PP_HTONL(LWIP_MAKEU32(192, 168, 1, 7)), PP_HTONL(LWIP_MAKEU32(224, 0, 0, 251)), LWIP_IANA_PORT_MDNS, LWIP_IANA_PORT_MDNS, len);
        break;
    default:
        at = put_eth(at, BROADCAST_MAC, ETHTYPE_IP);
        break;
    }
    const size_t frame_len = static_cast<size_t>(at - frame) + len;
    if (max_frame_len > sizeof(frame) || frame_len > max_frame_len) {
        abort(); // header_len() or max_frame_len does not agree with the frame buffer
    }
    std::memcpy(at, data, len);
    if ((ctl & 0x07) == 3) {
        // Make the client read the options: a reply with our xid and MAC, and the magic cookie.
        // The fuzzer controls the rest, so short messages stay short.
        auto *msg = reinterpret_cast<dhcp_msg *>(at);
        const dhcp *state = netif_dhcp_data(&nif);
        if (len > offsetof(dhcp_msg, op)) {
            msg->op = DHCP_BOOTREPLY;
        }
        if (len >= offsetof(dhcp_msg, xid) + sizeof(msg->xid) && state != nullptr) {
            msg->xid = lwip_htonl(state->xid);
        }
        if (len >= offsetof(dhcp_msg, chaddr) + ETH_HWADDR_LEN) {
            std::memcpy(msg->chaddr, OUR_MAC, ETH_HWADDR_LEN);
        }
        if (len >= offsetof(dhcp_msg, cookie) + sizeof(msg->cookie)) {
            msg->cookie = PP_HTONL(DHCP_MAGIC_COOKIE);
        }
    }

    // One custom pbuf for each frame, as the RX path of the firmware (lib/WUI/pbuf_rx.cpp) gives.
    // Its own malloc block, so that ASan finds a read past the frame.
    auto *custom = static_cast<pbuf_custom *>(std::malloc(sizeof(pbuf_custom) + frame_len));
    if (custom == nullptr) {
        abort();
    }
    custom->custom_free_function = free_rx_pbuf;
    auto *payload = reinterpret_cast<u8_t *>(custom + 1);
    std::memcpy(payload, frame, frame_len);
    pbuf *p = pbuf_alloced_custom(PBUF_RAW, static_cast<u16_t>(frame_len), PBUF_POOL, custom, payload, static_cast<u16_t>(frame_len));
    if (nif.input(p, &nif) != ERR_OK) {
        pbuf_free(p);
    }
    run_timers((ctl >> 4) & 0x07);
}

void setup(bool static_ip, bool wifi) {
    now_ms = 0;
    rand_state = 1;
    sys_timeouts_init();
    ip4_addr_t addr, mask, gw;
    if (static_ip) {
        IP4_ADDR(&addr, 192, 168, 1, 50);
        IP4_ADDR(&mask, 255, 255, 255, 0);
        IP4_ADDR(&gw, 192, 168, 1, 1);
    } else {
        ip4_addr_set_zero(&addr);
        ip4_addr_set_zero(&mask);
        ip4_addr_set_zero(&gw);
    }
    if (netif_add(&nif, &addr, &mask, &gw, nullptr, netif_init_fn, ethernet_input) == nullptr) {
        abort();
    }
    if (wifi) {
        nif.name[0] = 'w'; // as espif_init() in lib/WUI/espif.cpp
        nif.name[1] = 'l';
    }
    netif_set_default(&nif);
    netif_set_up(&nif);
    netif_set_link_up(&nif);
    // As lib/WUI/wui.cpp: the responder with the PrusaLink service.
    mdns_resp_add_netif(&nif);
    mdns_resp_add_service_prusalink(&nif);
    if (!static_ip && dhcp_start(&nif) != ERR_OK) {
        abort();
    }
}

void teardown() {
    // As lib/WUI/wui.cpp when an interface goes down: mDNS stops, the netif stays.
    mdns_resp_remove_netif(&nif);
    dhcp_release_and_stop(&nif);
    run_timers(120); // expire the reassembly buffers and the delayed mDNS packets
    dhcp_cleanup(&nif);
    netif_remove(&nif);
    clear_timeouts();
}

} // namespace

extern "C" u32_t sys_now(void) {
    return now_ms;
}

extern "C" uint32_t fuzz_lwip_rand(void) {
    rand_state = rand_state * 1103515245u + 12345u;
    return rand_state;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static bool initialized = false;
    if (!initialized) {
        lwip_init();
        clear_timeouts(); // setup() starts them for each input
        mdns_resp_init();
        initialized = true;
    }
    if (size < 1) {
        return 0;
    }
    const bool wifi = (data[0] & 0x02) != 0;
    const size_t max_frame_len = wifi ? WIFI_MAX_FRAME_LEN : ETH_MAX_FRAME_LEN;
    setup(data[0] & 0x01, wifi);
    data++;
    size--;

    while (size >= 3) {
        const u8_t ctl = data[0];
        size_t len = data[1] | (static_cast<size_t>(data[2]) << 8);
        data += 3;
        size -= 3;
        if (len > size) {
            len = size;
        }
        // The record bytes and the headers in front of them make one frame.
        if (len > max_frame_len - header_len(ctl)) {
            len = max_frame_len - header_len(ctl);
        }
        send_record(ctl, data, len, max_frame_len);
        data += len;
        size -= len;
    }

    teardown();
    return 0;
}
