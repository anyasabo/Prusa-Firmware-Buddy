// Runs Buddy's vendored lwIP (Ethernet, ARP, IPv4 with reassembly and fragmentation, ICMP) with the
// heap pools of the firmware (include/buddy/lwippools.h). On the printer, each lwIP assert is a
// BSOD (src/buddy/lwip.cpp), so no packet from the network may make lwIP assert.
//
// The echo request scenario: a host on the LAN sends an echo request in two IPv4 fragments. The
// printer has no ARP entry for the host. The reply is larger than the MTU, so ip4_frag() cuts it
// into two fragments of 1500 bytes. Each fragment refers to the data of the request (PBUF_REF).
// While the ARP request is pending, etharp_query() copies the fragment into one PBUF_RAM pbuf. That
// copy (1532 bytes on the printer, 1544 bytes on the 64-bit host, plus the pool header) is larger
// than the largest heap pool (1512 bytes). Without the mem.c patch, mem_malloc() asserts.

#include <lwip/def.h>
#include <lwip/etharp.h>
#include <lwip/inet_chksum.h>
#include <lwip/init.h>
#include <lwip/mem.h>
#include <lwip/memp.h>
#include <lwip/netif.h>
#include <lwip/pbuf.h>
#include <lwip/prot/etharp.h>
#include <lwip/prot/ethernet.h>
#include <lwip/prot/iana.h>
#include <lwip/prot/icmp.h>
#include <lwip/prot/ip.h>
#include <lwip/prot/ip4.h>
#include <lwip/stats.h>
#include <netif/ethernet.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C" u32_t sys_now(void) {
    return 0;
}

namespace {

using Frame = std::vector<u8_t>;

constexpr eth_addr OUR_MAC = { { 0x10, 0x9c, 0x70, 0x00, 0x00, 0x01 } };
constexpr eth_addr PEER_MAC = { { 0x02, 0x00, 0x00, 0x00, 0x00, 0x02 } };
constexpr u32_t OUR_IP = PP_HTONL(LWIP_MAKEU32(192, 168, 1, 50));
constexpr u32_t PEER_IP = PP_HTONL(LWIP_MAKEU32(192, 168, 1, 7));
// The payload of a full IPv4 fragment on Ethernet: 1500 - 20, a multiple of 8.
constexpr size_t FRAGMENT_DATA_LEN = 1480;

std::vector<Frame> sent;

err_t linkoutput(netif *, pbuf *p) {
    Frame frame(p->tot_len);
    pbuf_copy_partial(p, frame.data(), p->tot_len, 0);
    sent.push_back(std::move(frame));
    return ERR_OK; // the caller keeps the pbuf
}

err_t netif_init_fn(netif *n) {
    n->hwaddr_len = ETH_HWADDR_LEN;
    std::memcpy(n->hwaddr, OUR_MAC.addr, ETH_HWADDR_LEN);
    n->mtu = 1500; // as lib/WUI/ethernetif.c and lib/WUI/espif.cpp
    n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
    n->output = etharp_output;
    n->linkoutput = linkoutput;
    return ERR_OK;
}

void free_rx_pbuf(pbuf *p) {
    std::free(p); // the pbuf_custom is at the start of the block
}

// One custom pbuf for each frame, with the payload at the start of the frame, as the RX path of
// the firmware (lib/WUI/pbuf_rx.cpp) gives it to lwIP.
void input_frame(netif &nif, const Frame &frame) {
    auto *custom = static_cast<pbuf_custom *>(std::malloc(sizeof(pbuf_custom) + frame.size()));
    REQUIRE(custom != nullptr);
    custom->custom_free_function = free_rx_pbuf;
    auto *payload = reinterpret_cast<u8_t *>(custom + 1);
    std::memcpy(payload, frame.data(), frame.size());
    const auto len = static_cast<u16_t>(frame.size());
    pbuf *p = pbuf_alloced_custom(PBUF_RAW, len, PBUF_POOL, custom, payload, len);
    if (nif.input(p, &nif) != ERR_OK) {
        pbuf_free(p);
    }
}

Frame eth_frame(const eth_addr &dst, const eth_addr &src, u16_t type, const u8_t *payload, size_t len) {
    Frame frame(SIZEOF_ETH_HDR + len);
    auto *eth = reinterpret_cast<eth_hdr *>(frame.data());
    eth->dest = dst;
    eth->src = src;
    eth->type = lwip_htons(type);
    std::memcpy(frame.data() + SIZEOF_ETH_HDR, payload, len);
    return frame;
}

// The Ethernet frames of one echo request from the peer, with icmp_len bytes of ICMP message, cut
// into IPv4 fragments of at most 1500 bytes.
std::vector<Frame> echo_request(size_t icmp_len, u16_t ip_id) {
    std::vector<u8_t> icmp(icmp_len);
    for (size_t i = 0; i < icmp_len; i++) {
        icmp[i] = static_cast<u8_t>(i);
    }
    auto *echo = reinterpret_cast<icmp_echo_hdr *>(icmp.data());
    echo->type = ICMP_ECHO;
    echo->code = 0;
    echo->chksum = 0;
    echo->id = PP_HTONS(1);
    echo->seqno = lwip_htons(ip_id);
    echo->chksum = inet_chksum(icmp.data(), static_cast<u16_t>(icmp_len));

    std::vector<Frame> frames;
    for (size_t offset = 0; offset < icmp_len; offset += FRAGMENT_DATA_LEN) {
        const size_t data_len = std::min(FRAGMENT_DATA_LEN, icmp_len - offset);
        const bool more = offset + data_len < icmp_len;
        std::vector<u8_t> packet(IP_HLEN + data_len);
        auto *iph = reinterpret_cast<ip_hdr *>(packet.data());
        IPH_VHL_SET(iph, 4, IP_HLEN / 4);
        IPH_TOS_SET(iph, 0);
        IPH_LEN_SET(iph, lwip_htons(static_cast<u16_t>(packet.size())));
        IPH_ID_SET(iph, lwip_htons(ip_id));
        IPH_OFFSET_SET(iph, lwip_htons(static_cast<u16_t>((offset / 8) | (more ? IP_MF : 0))));
        IPH_TTL_SET(iph, 64);
        IPH_PROTO_SET(iph, IP_PROTO_ICMP);
        IPH_CHKSUM_SET(iph, 0);
        iph->src.addr = PEER_IP;
        iph->dest.addr = OUR_IP;
        IPH_CHKSUM_SET(iph, inet_chksum(iph, IP_HLEN));
        std::memcpy(packet.data() + IP_HLEN, icmp.data() + offset, data_len);
        frames.push_back(eth_frame(OUR_MAC, PEER_MAC, ETHTYPE_IP, packet.data(), packet.size()));
    }
    return frames;
}

Frame arp_reply() {
    etharp_hdr arp {};
    arp.hwtype = PP_HTONS(LWIP_IANA_HWTYPE_ETHERNET);
    arp.proto = PP_HTONS(ETHTYPE_IP);
    arp.hwlen = ETH_HWADDR_LEN;
    arp.protolen = sizeof(ip4_addr_t);
    arp.opcode = PP_HTONS(ARP_REPLY);
    arp.shwaddr = PEER_MAC;
    std::memcpy(&arp.sipaddr, &PEER_IP, sizeof(PEER_IP));
    arp.dhwaddr = OUR_MAC;
    std::memcpy(&arp.dipaddr, &OUR_IP, sizeof(OUR_IP));
    return eth_frame(OUR_MAC, PEER_MAC, ETHTYPE_ARP, reinterpret_cast<const u8_t *>(&arp), sizeof(arp));
}

u16_t eth_type(const Frame &frame) {
    REQUIRE(frame.size() >= SIZEOF_ETH_HDR);
    return lwip_ntohs(reinterpret_cast<const eth_hdr *>(frame.data())->type);
}

std::array<mem_size_t, MEMP_MAX> pools_used() {
    std::array<mem_size_t, MEMP_MAX> used {};
    for (size_t i = 0; i < MEMP_MAX; i++) {
        used[i] = lwip_stats.memp[i]->used;
    }
    return used;
}

void init_lwip_once() {
    static bool initialized = false;
    if (!initialized) {
        lwip_init();
        initialized = true;
    }
}

// A static address, as a printer with a static IP (DHCP is not necessary for the scenario).
struct Interface {
    netif nif {};

    Interface() {
        init_lwip_once();
        sent.clear();
        ip4_addr_t addr, mask, gw;
        IP4_ADDR(&addr, 192, 168, 1, 50);
        IP4_ADDR(&mask, 255, 255, 255, 0);
        IP4_ADDR(&gw, 192, 168, 1, 1);
        REQUIRE(netif_add(&nif, &addr, &mask, &gw, nullptr, netif_init_fn, ethernet_input) != nullptr);
        netif_set_up(&nif);
        netif_set_link_up(&nif);
        sent.clear(); // netif_set_link_up() can send a gratuitous ARP
    }

    ~Interface() {
        netif_remove(&nif); // also removes the ARP entries of the netif
    }
};

} // namespace

TEST_CASE("mem_malloc returns NULL for a size above the largest heap pool", "[lwip_pools]") {
    init_lwip_once();
    const auto used_before = pools_used();
    const auto errors_before = lwip_stats.mem.err;

    // 1512 bytes is the largest pool of include/buddy/lwippools.h.
    CHECK(mem_malloc(1600) == nullptr);
    CHECK(mem_malloc(0xff00) == nullptr);
    CHECK(lwip_stats.mem.err == errors_before + 2);

    // mem_malloc() adds the pool header to the 16-bit size. Near 0xffff, that sum wraps and must
    // not select the smallest pool. pbuf_alloc() checks only its own sum (the pbuf struct and the
    // data), so the sizes near 0xffff reach the sum in mem_malloc().
    for (u32_t size = 0xff00; size <= 0xffff; size++) {
        INFO("size " << size);
        // Free a wrong result, so that the next sizes still find a free entry in the small pool.
        void *mem = mem_malloc(static_cast<mem_size_t>(size));
        CHECK(mem == nullptr);
        if (mem != nullptr) {
            mem_free(mem);
        }
        pbuf *p = pbuf_alloc(PBUF_RAW, static_cast<u16_t>(size), PBUF_RAM);
        CHECK(p == nullptr);
        if (p != nullptr) {
            pbuf_free(p);
        }
    }

    void *largest = mem_malloc(1512);
    REQUIRE(largest != nullptr);
    mem_free(largest);
    CHECK(pools_used() == used_before);
}

TEST_CASE("Echo reply in two fragments to a host without an ARP entry", "[lwip_pools]") {
    Interface iface;
    const auto used_before = pools_used();
    const auto errors_before = lwip_stats.mem.err;

    // The reply needs two fragments of 1500 bytes. The ARP entry is pending, so etharp_query()
    // copies each fragment. The copy does not fit in a heap pool, so lwIP drops the fragment.
    for (const Frame &frame : echo_request(2 * FRAGMENT_DATA_LEN, 7)) {
        input_frame(iface.nif, frame);
    }
    REQUIRE(sent.size() == 1);
    CHECK(eth_type(sent[0]) == ETHTYPE_ARP);
    CHECK(lwip_stats.mem.err == errors_before + 2);

    // No fragment is in the ARP queue, so the ARP reply sends nothing.
    sent.clear();
    input_frame(iface.nif, arp_reply());
    CHECK(sent.empty());

    // With a stable ARP entry, lwIP sends the fragments with no copy.
    for (const Frame &frame : echo_request(2 * FRAGMENT_DATA_LEN, 8)) {
        input_frame(iface.nif, frame);
    }
    REQUIRE(sent.size() == 2);
    for (const Frame &frame : sent) {
        CHECK(eth_type(frame) == ETHTYPE_IP);
        CHECK(frame.size() == SIZEOF_ETH_HDR + IP_HLEN + FRAGMENT_DATA_LEN);
    }
    const auto *first = reinterpret_cast<const ip_hdr *>(sent[0].data() + SIZEOF_ETH_HDR);
    CHECK(IPH_PROTO(first) == IP_PROTO_ICMP);
    CHECK(sent[0][SIZEOF_ETH_HDR + IP_HLEN] == ICMP_ER);

    // All pool entries are free again (the ARP entry uses no pool entry).
    CHECK(pools_used() == used_before);
}

TEST_CASE("Echo reply that fits in one frame to a host without an ARP entry", "[lwip_pools]") {
    Interface iface;
    const auto used_before = pools_used();

    // A reply of 1420 bytes needs no fragment. lwIP makes the reply in the pbuf of the request, and
    // that pbuf needs no copy (PBUF_NEEDS_COPY() is false for the RX pbuf). lwIP keeps it in the
    // ARP queue and sends it after the ARP reply.
    for (const Frame &frame : echo_request(1400, 9)) {
        input_frame(iface.nif, frame);
    }
    REQUIRE(sent.size() == 1);
    CHECK(eth_type(sent[0]) == ETHTYPE_ARP);

    sent.clear();
    input_frame(iface.nif, arp_reply());
    REQUIRE(sent.size() == 1);
    CHECK(eth_type(sent[0]) == ETHTYPE_IP);
    CHECK(sent[0][SIZEOF_ETH_HDR + IP_HLEN] == ICMP_ER);
    CHECK(pools_used() == used_before);
}
