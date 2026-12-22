
#include <AddrList.h>
#include <sys/socket.h>

#include "MocklwIP.h"
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "user_interface.h"

esp8266::AddressListImplementation::AddressList addrList;

#include <lwip/ip_addr.h>
#include <lwip/ip6_addr.h>

#include <arpa/inet.h>
#include <sys/types.h>
#include <netinet/in.h>
#include <netdb.h>

#include "include/ClientContext.h"
#include "include/UdpContext.h"

#include <net/if.h>
#include <ifaddrs.h>
#include <errno.h>

#include <string>
#include <set>

#ifndef MOCK_USE_NETLINK
#if defined(__linux__)
#define MOCK_USE_NETLINK 1
#else
#define MOCK_USE_NETLINK 0
#endif
#endif

#if MOCK_USE_NETLINK
#if defined(__linux__)
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <linux/if_addr.h>
#endif
#endif

namespace
{

void mock_netif_ip4_set(netif& out, const ip_addr_t* addr)
{
    out.ip_addr = out.gw = *addr;
    out.netmask          = IPADDR4_INIT_BYTES(255, 255, 255, 0);
}

ip_addr_t mock_make_ip_addr(const in_addr* s_addr)
{
    uint32_t u_addr = s_addr->s_addr;
    return IPADDR4_INIT(u_addr);
}

#if LWIP_IPV6
bool mock_netif_ip6_set(netif& out, size_t index, const ip_addr_t* addr)
{
    if (index < LWIP_IPV6_NUM_ADDRESSES)
    {
        out.ip6_addr[index]       = *addr;
        out.ip6_addr_state[index] = IP6_ADDR_VALID;
#if LWIP_IPV6_ADDRESS_LIFETIMES
        out.ip6_addr_valid_life[index] = IP6_ADDR_LIFE_STATIC;
        out.ip6_addr_pref_life[index]  = IP6_ADDR_LIFE_STATIC;
#endif
        return true;
    }

    return false;
}

ip_addr_t mock_make_ip_addr(const in6_addr* s_addr)
{
    uint32_t u_addr[4];
    memcpy(&u_addr[0], &s_addr->s6_addr32[0], sizeof(s_addr->s6_addr32));
    return IPADDR6_INIT(u_addr[0], u_addr[1], u_addr[2], u_addr[3]);
}
#endif

#if defined(__linux__)
static unsigned int netlink_seq = 1;

struct Netlink
{
    Netlink()
    {
        _fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_ROUTE);
        if (_fd < 0)
            perror("netlink socket");

        if (bind(_fd, reinterpret_cast<sockaddr*>(&nladdr), sizeof(nladdr)) == -1)
        {
            perror("netlink bind");
            close(_fd);
            return;
        }

        sockaddr_nl kernel_nladdr {};
        kernel_nladdr.nl_family = AF_NETLINK;
        if (connect(_fd, reinterpret_cast<sockaddr*>(&kernel_nladdr), sizeof(kernel_nladdr)) == -1)
        {
            perror("netlink connect");
            close(_fd);
            return;
        }
    }

    ~Netlink()
    {
        if (_fd > 0)
            close(_fd);
    }

    // ref. netlink(3) and netlink(7)
    // customized payload w/ mandatory header format

    // get a general idea about the link configuration
    bool send_getlink()
    {
        struct
        {
            nlmsghdr  nlh;
            ifinfomsg ifi;
        } req {};

        _seq = ++netlink_seq;

        req.nlh.nlmsg_len   = NLMSG_LENGTH(sizeof(ifinfomsg));
        req.nlh.nlmsg_type  = RTM_GETLINK;
        req.nlh.nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK | NLM_F_DUMP;
        req.nlh.nlmsg_seq   = _seq;

        iovec iov {
            .iov_base = &req,
            .iov_len  = sizeof(req),
        };

        msghdr msg {
            .msg_name    = &nladdr,
            .msg_namelen = sizeof(nladdr),
            .msg_iov     = &iov,
            .msg_iovlen  = 1,
        };

        return sendmsg(_fd, &msg, 0) > 0;
    }

    bool send_getaddr(int family)
    {
        struct
        {
            nlmsghdr  nlh;
            ifaddrmsg ifa;
        } req {};

        _seq = ++netlink_seq;

        req.nlh.nlmsg_len   = NLMSG_LENGTH(sizeof(ifaddrmsg));
        req.nlh.nlmsg_type  = RTM_GETADDR;
        req.nlh.nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK | NLM_F_DUMP;
        req.nlh.nlmsg_seq   = _seq;
        req.ifa.ifa_family  = family;

        static_assert(sizeof(req) == NLMSG_LENGTH(sizeof(ifaddrmsg)));
        iovec iov_send {
            .iov_base = &req,
            .iov_len  = sizeof(req),
        };

        msghdr msg_send {
            .msg_name    = &nladdr,
            .msg_namelen = sizeof(nladdr),
            .msg_iov     = &iov_send,
            .msg_iovlen  = 1,
        };

        return sendmsg(_fd, &msg_send, 0) > 0;
    }

    ssize_t recv(void* buf, size_t len)
    {
        sockaddr_nl nladdr = {
            .nl_family = AF_NETLINK,
        };

        iovec iov = {
            .iov_base = buf,
            .iov_len  = len,
        };

        msghdr msg = {
            .msg_name    = &nladdr,
            .msg_namelen = sizeof(nladdr),
            .msg_iov     = &iov,
            .msg_iovlen  = 1,
        };

        ssize_t slen = recvmsg(_fd, &msg, 0);
        if (slen < 0)
        {
            if (errno == EINTR)
                return -1;
            perror("recvmsg");
            return 0;
        }

        if (msg.msg_flags & MSG_TRUNC)
        {
            fprintf(stderr, "ERROR: Netlink message truncated! Increase buffer size.\n");
            return 0;
        }

        return slen;
    }

private:
    sockaddr_nl  nladdr { AF_NETLINK };
    unsigned int _seq = 0;
    int          _fd  = -1;
};

alignas(NLMSG_ALIGNTO) static nlmsghdr netlink_hbuf[8192 / sizeof(nlmsghdr)];

template<typename T>
void netlink_getaddr(int family, T&& callback)
{
    Netlink nl;
    if (!nl.send_getlink())
    {
        perror("RTM_GETLINK");
        return;
    }

    std::set<unsigned int> netlink_ignore;

    for (;;)
    {
        ssize_t len = nl.recv(&netlink_hbuf[0], sizeof(netlink_hbuf));
        if (len == 0)
            break;

        size_t rem = static_cast<size_t>(len);
        for (auto* nlh = static_cast<nlmsghdr*>(&netlink_hbuf[0]); NLMSG_OK(nlh, rem);
             nlh       = NLMSG_NEXT(nlh, rem))
        {
            switch (nlh->nlmsg_type)
            {
            case NLMSG_DONE:
            case NLMSG_ERROR:
                goto send_getaddr;
            }

            auto* ifi = reinterpret_cast<ifinfomsg*>(NLMSG_DATA(nlh));
            if (((ifi->ifi_flags & IFF_UP) == 0) || ((ifi->ifi_flags & IFF_LOOPBACK) != 0))
                netlink_ignore.insert(ifi->ifi_index);
        }
    }

send_getaddr:
    if (!nl.send_getaddr(family))
    {
        perror("RTM_GETADDR");
        return;
    }

    bool done = false;

    for (;;)
    {
        ssize_t len = nl.recv(&netlink_hbuf[0], sizeof(netlink_hbuf));
        if (len == 0)
            break;

        size_t rem = static_cast<size_t>(len);
        for (struct nlmsghdr* nlh = (struct nlmsghdr*)&netlink_hbuf[0]; NLMSG_OK(nlh, rem);
             nlh                  = NLMSG_NEXT(nlh, rem))
        {
            switch (nlh->nlmsg_type)
            {
            case NLMSG_DONE:
            case NLMSG_ERROR:
                return;
            }

            if (nlh->nlmsg_flags & NLM_F_DUMP_INTR)
                return;

            auto* ifa = static_cast<ifaddrmsg*>(NLMSG_DATA(nlh));
            if (netlink_ignore.find(ifa->ifa_index) != netlink_ignore.end())
                continue;

            uint32_t flags = ifa->ifa_flags;
            void*    addr  = nullptr;

            int rtl = IFA_PAYLOAD(nlh);
            for (auto* rta = IFA_RTA(ifa); RTA_OK(rta, rtl); rta = RTA_NEXT(rta, rtl))
            {
                if (rta->rta_type == IFA_LOCAL || rta->rta_type == IFA_ADDRESS)
                {
                    addr = RTA_DATA(rta);
                }
                else if (rta->rta_type == IFA_FLAGS)
                {
                    memcpy(&flags, RTA_DATA(rta), sizeof(flags));
                }
            }

            if (!done)
                done = callback(ifa, addr, flags);
        }
    }
}

void netlink_addr4(netif& out, unsigned int& interface_index)
{
    unsigned int ifa_index = interface_index;
    interface_index        = 0;

    netlink_getaddr(AF_INET,
                    [&](ifaddrmsg* ifa, void* vaddr, uint32_t)
                    {
                        if (ifa_index != 0 && ifa->ifa_index != ifa_index)
                            return false;

                        in_addr addr;
                        memcpy(&addr, static_cast<in_addr*>(vaddr), sizeof(addr));

                        if ((ifa->ifa_scope & RT_SCOPE_HOST) != 0)
                            return false;

                        interface_index = ifa->ifa_index;
                        ifa_index       = ifa->ifa_index;

                        ip_addr_t tmp = IPADDR4_INIT(addr.s_addr);
                        mock_netif_ip4_set(out, &tmp);

                        return true;
                    });
}

#if LWIP_IPV6
void netlink_addr6(netif& out, unsigned int& interface_index)
{
    size_t ip6_addr_index = 0;

    netlink_getaddr(AF_INET6,
                    [&](ifaddrmsg* ifa, void* vaddr, uint32_t flags)
                    {
                        constexpr auto flags_mask
                            = (IFA_F_DEPRECATED | IFA_F_TENTATIVE | IFA_F_DADFAILED);
                        if ((flags & flags_mask) != 0)
                            return false;

                        if (interface_index != 0 && ifa->ifa_index != interface_index)
                            return false;

                        if ((ifa->ifa_scope & RT_SCOPE_HOST) != 0)
                            return false;

                        ip_addr_t addr = mock_make_ip_addr(static_cast<in6_addr*>(vaddr));
                        return !mock_netif_ip6_set(out, ip6_addr_index++, &addr);
                    });
}
#endif
#endif

// macOS/BSD netlink API is different. fallback to original getifaddrs to select first valid ip
// TODO getifaddrs doesnt have scope flags. basic checks for ifa_index of loopback and link-local
// TODO limited to 1 ipv4, 1 global ipv6 and local ipv6
#if !MOCK_USE_NETLINK
struct IfaddrsPtr
{
    IfaddrsPtr()
    {
        if (getifaddrs(&_ptr) != 0)
            perror("getifaddrs");
    }

    ~IfaddrsPtr()
    {
        freeifaddrs(_ptr);
    }

    ifaddrs* get() const
    {
        return _ptr;
    }

private:
    ifaddrs* _ptr = nullptr;
};

void generic_addr(netif& out, unsigned int& interface_index, int family)
{
    IfaddrsPtr             tmp;
    std::set<unsigned int> ifa_index_ignore;

    ip_addr_t        addr;
    sockaddr_storage s_addr;

    unsigned int s6_idx    = 0;
    bool         s6_global = false;
    bool         s6_local  = false;

    for (auto ifa = tmp.get(); ifa != nullptr; ifa = ifa->ifa_next)
    {
        unsigned int ifa_index = if_nametoindex(ifa->ifa_name);
        if (interface_index != 0 && ifa_index != interface_index)
            continue;

        if (ifa_index_ignore.find(ifa_index) != ifa_index_ignore.end())
            continue;

        if (!ifa->ifa_addr)
            continue;

        if (ifa->ifa_addr->sa_family != family)
            continue;

        switch (family)
        {
        case AF_INET:
            memcpy(&s_addr, ifa->ifa_addr, sizeof(sockaddr_in));
            addr = mock_make_ip_addr(&reinterpret_cast<const sockaddr_in*>(&s_addr)->sin_addr);
            if (ip4_addr_islinklocal(ip_2_ip4(&addr)) || ip4_addr_isloopback(ip_2_ip4(&addr)))
            {
                ifa_index_ignore.insert(ifa_index);
                continue;
            }

            interface_index = ifa_index;
            mock_netif_ip4_set(out, &addr);
            goto return_done;

        case AF_INET6:
            memcpy(&s_addr, ifa->ifa_addr, sizeof(sockaddr_in6));
            addr = mock_make_ip_addr(&reinterpret_cast<const sockaddr_in6*>(&s_addr)->sin6_addr);
            if (ip6_addr_isloopback(ip_2_ip6(&addr)) || ip6_addr_islinklocal(ip_2_ip6(&addr)))
                ifa_index_ignore.insert(ifa_index);

            if (!s6_global && ip6_addr_isglobal(ip_2_ip6(&addr)))
            {
                s6_global = true;
                mock_netif_ip6_set(out, s6_idx++, &addr);
            }

            if (!s6_local && ip6_addr_isuniquelocal(ip_2_ip6(&addr)))
            {
                s6_local = true;
                mock_netif_ip6_set(out, s6_idx++, &addr);
            }

            break;
        }
    }

return_done:
    return;
}
#endif

// no-op. initializee loopback interface defaults, but dont set it as UP
netif make_loopback_netif(u8_t num)
{
    netif out;
    out.name[0] = 'l';
    out.name[1] = 'o';
    out.num     = num;

    out.ip_addr = IPADDR4_INIT_BYTES(127, 0, 0, 1);
    out.gw      = out.ip_addr;

    out.netmask = IPADDR4_INIT_BYTES(255, 0, 0, 0);

#if LWIP_IPV6
    IP_ADDR6_HOST(out.ip6_addr, 0, 0, 0, 0x00000001UL);
    out.ip6_addr_state[0] = IP6_ADDR_VALID;
#endif

    // TODO mdns would publish A and AAAA of every UP netif
    //out.flags = NETIF_FLAG_UP | NETIF_FLAG_LINK_UP;

    out.next = nullptr;

    return out;
}

// sometimes required for user_interface and WiFi APIs
static constexpr uint8_t mock_hwaddr[] { 0x0, 0xba, 0x7a, 0xb1, 0xe0, 0x42 };
static_assert(sizeof(mock_hwaddr) == sizeof(netif::hwaddr));

// no-op. initialized, but not set as UP
netif make_ap_netif(u8_t num)
{
    netif out {};
    out.name[0] = 'a';
    out.name[1] = 'p';
    out.num     = num;

    memcpy(&out.hwaddr[0], &mock_hwaddr[0], sizeof(out.hwaddr));
    out.hwaddr[0]  = 0xda;
    out.hwaddr_len = sizeof(out.hwaddr);

    out.ip_addr = IPADDR4_INIT_BYTES(192, 168, 4, 1);
    out.gw      = out.ip_addr;

    out.netmask = IPADDR4_INIT_BYTES(255, 255, 255, 0);

    return out;
}

// generic netif that represents *some* network interface from the host
// use global option -i (host_interface name) to select interface/address
struct HostNetif
{
    unsigned int idx;
    netif        value;
};

// TODO netlink for macOS/BSD/etc.
#ifdef MOCK_USE_NETLINK
#define PREPARE_ADDR4 netlink_addr4
#define PREPARE_ADDR6 netlink_addr6
#else
#define PREPARE_ADDR4(out, index) generic_addr(out, index, AF_INET)
#define PREPARE_ADDR6(out, index) generic_addr(out, index, AF_INET6)
#endif

HostNetif prepare_host_netif(u8_t num, const char* name)
{
    // use the first IP address of non-local interface
    // either specified through `host_interface` or first in ifaddrs list

    netif out {};
    out.name[0] = 's';
    out.name[1] = 't';

    memcpy(&out.hwaddr[0], &mock_hwaddr[0], sizeof(out.hwaddr));
    out.hwaddr[0]  = 0xd8;
    out.hwaddr_len = sizeof(out.hwaddr);

    out.ip_addr = IPADDR4_INIT(0);
    out.netmask = IPADDR4_INIT(0);
    out.gw      = IPADDR4_INIT(0);

    unsigned int idx = 0;
    if (name)
    {
        idx = if_nametoindex(name);
        if (idx == 0)
        {
            perror("if_nametoindex");
            exit(EXIT_FAILURE);
        }

        mockverbose("selected host interface '%s'\n", name);
    }

    PREPARE_ADDR4(out, idx);
    if (idx == 0)
    {
        fprintf(stderr, MOCK "TODO netif0 missing IPv4 addresses");
        exit(EXIT_FAILURE);
    }

    out.flags |= NETIF_FLAG_IGMP;

#if LWIP_IPV6
    PREPARE_ADDR6(out, idx);
    if (ip6_addr_isvalid(out.ip6_addr_state[0]))
        out.flags |= NETIF_FLAG_MLD6;
#endif

    out.flags = NETIF_FLAG_UP | NETIF_FLAG_LINK_UP;
    out.next  = nullptr;
    out.num   = num;

    return HostNetif { idx, out };
}

struct AddrPort
{
    IPAddress addr;
    uint16_t  port;
};

template<typename T>
AddrPort getAddrPort(int fd, T&& getsomename)
{
    AddrPort out;

    sockaddr_storage peer;
    socklen_t        peer_len = sizeof(peer);
    if (getsomename(fd, reinterpret_cast<sockaddr*>(&peer), &peer_len) < 0)
    {
        perror("socket addr/port");
        return out;
    }

    const char* ntop = nullptr;
    char        buf[INET6_ADDRSTRLEN] {};

    if (peer.ss_family == AF_INET && sizeof(sockaddr_in) == peer_len)
    {
        sockaddr_in s_peer;
        memcpy(&s_peer, &peer, sizeof(s_peer));
        ntop     = inet_ntop(AF_INET, &s_peer.sin_addr, &buf[0], INET_ADDRSTRLEN);
        out.addr = mock_make_ip_addr(&s_peer.sin_addr);
        out.port = s_peer.sin_port;
    }
#if LWIP_IPV6
    else if (peer.ss_family == AF_INET6 && sizeof(sockaddr_in6) == peer_len)
    {
        sockaddr_in6 s_peer;
        memcpy(&s_peer, &peer, sizeof(s_peer));
        ntop     = inet_ntop(AF_INET6, &s_peer.sin6_addr, &buf[0], INET6_ADDRSTRLEN);
        out.addr = mock_make_ip_addr(&s_peer.sin6_addr);
        out.port = s_peer.sin6_port;
    }
#endif

    if (ntop)
        mockverbose(" %s => %s\n", __PRETTY_FUNCTION__, ntop);

    return out;
}

AddrPort getPeerAddrPort(int fd)
{
    return getAddrPort(fd, getpeername);
}

AddrPort getSockAddrPort(int fd)
{
    return getAddrPort(fd, getsockname);
}

}  // namespace

uint16_t UdpContext::getLocalPort() const
{
    return ::getSockAddrPort(_sock).port;
}

IPAddress ClientContext::getRemoteAddress() const
{
    return ::getPeerAddrPort(_sock).addr;
}

uint16_t ClientContext::getRemotePort() const
{
    return ::getPeerAddrPort(_sock).port;
}

IPAddress ClientContext::getLocalAddress() const
{
    return ::getSockAddrPort(_sock).addr;
}

uint16_t ClientContext::getLocalPort() const
{
    return ::getSockAddrPort(_sock).port;
}

extern "C"
{
    // globally accessible list of interfaces, part of lwIP API
    netif* netif_list;

    // "default network interface", part of lwIP API
    netif* netif_default;

    // glue-lwip compatibility
    netif netif_git[2];

    // direct access to the mapped interface struct
    netif* netif0;

    const char*  netif0_name = "(unknown)";
    unsigned int netif0_idx;
    uint32_t     netif0_mcast_address;

    // TODO reconfigure if host reconfigures
    void mock_netif_init()
    {
        uint8_t netif_num = 0;

        static auto netif_lo = make_loopback_netif(netif_num++);

        const auto host_netif = prepare_host_netif(netif_num++, host_interface);
        netif0_idx            = host_netif.idx;

        netif_git[STATION_IF] = host_netif.value;
        netif_default         = &netif_git[STATION_IF];

        netif0               = netif_default;
        netif0_mcast_address = ip_2_ip4(&netif0->ip_addr)->addr;

        netif_git[SOFTAP_IF] = make_ap_netif(netif_num++);

        netif* netifs[] {
            &netif_git[SOFTAP_IF],
            &netif_git[STATION_IF],
            &netif_lo,
        };

        for (auto* it : netifs)
        {
            it->next   = netif_list;
            netif_list = it;
        }

        if (host_interface)
            netif0_name = host_interface;
        else
        {
            static char tmp[IF_NAMESIZE] {};
            netif0_name = if_indextoname(netif0_idx, &tmp[0]);
        }

        const char* ntop = nullptr;
        char        buf[INET6_ADDRSTRLEN] {};

        for (netif* it = netif_list; it != nullptr; it = it->next)
        {
            mockverbose(" %c%c%hhu interface %s link %s\n", it->name[0], it->name[1], it->num,
                        netif_is_up(it) ? "UP" : "DOWN", netif_is_link_up(it) ? "UP" : "DOWN");
            if (it == netif0)
                mockverbose(" mapped from %s (%u)\n", netif0_name, netif0_idx);
            ntop = inet_ntop(AF_INET, &ip_2_ip4(&it->ip_addr)->addr, &buf[0], INET_ADDRSTRLEN);
            mockverbose(" - %s\n", ntop);
#if LWIP_IPV6
            for (size_t idx = 0; idx < std::size(it->ip6_addr); ++idx)
            {
                if (!ip6_addr_isvalid(netif_ip6_addr_state(it, idx)))
                    continue;

                const uint32_t (&addr6)[4] = netif_ip6_addr(it, idx)->addr;
                ntop                       = inet_ntop(AF_INET6, &addr6, &buf[0], INET6_ADDRSTRLEN);
                mockverbose(" - %s\n", ntop);
            }
#endif
            mockverbose("\n");
        }
    }

    // originally from ip.c and ip{4,6}_addr.c
#if LWIP_IPV4 && LWIP_IPV6
    const ip_addr_t ip_addr_any_type = IPADDR_ANY_TYPE_INIT;
#endif

    const ip_addr_t ip_addr_any       = IPADDR4_INIT(IPADDR_ANY);
    const ip_addr_t ip_addr_broadcast = IPADDR4_INIT(IPADDR_BROADCAST);

#if LWIP_IPV6
    const ip_addr_t ip6_addr_any = IPADDR6_INIT(0ul, 0ul, 0ul, 0ul);
#endif

    // TODO: #include core/ipv4/ip4_addr.c and core/ipv6/ip6_addr.c from lwIP ?
    // This requires pulling esp82xx-nonos-linklayer to bootstrap lwip2-src

    // TODO: any IPAddress tests/sketches for Mock would test libc funcs that we call

#define WITH_GETADDRINFO(STR, FAMILY, TMP) \
    addrinfo hints{}; \
    hints.ai_family = FAMILY; \
    hints.ai_flags = AI_NUMERICHOST; \
    if (getaddrinfo(STR, nullptr, &hints, &(TMP)) == 0)

    int ip4addr_aton(const char* cp, ip4_addr_t* out)
    {
        addrinfo* res {};

        WITH_GETADDRINFO(cp, AF_INET, res)
        {
            sockaddr_in sa4;
            memcpy(&sa4, reinterpret_cast<const sockaddr_in*>(res->ai_addr), sizeof(sa4));
            out->addr = sa4.sin_addr.s_addr;
            return 1;
        }

        return 0;
    }

#if LWIP_IPV6
    int ip6addr_aton(const char* cp, ip6_addr_t* out)
    {
        addrinfo* res {};

        WITH_GETADDRINFO(cp, AF_INET6, res)
        {
            sockaddr_in6 sa6;
            memcpy(&sa6, reinterpret_cast<const sockaddr_in6*>(res->ai_addr), sizeof(sa6));

            // XXX shinks from natural size, lwip typedef is not configurable
            // XXX assume it cant be anything but netif0 interface index
            out->zone = static_cast<uint8_t>(sa6.sin6_scope_id);

            memcpy(&out->addr[0], &sa6.sin6_addr, sizeof(out->addr));
            return 1;
        }

        return 0;
    }
#endif

}  // extern "C"
