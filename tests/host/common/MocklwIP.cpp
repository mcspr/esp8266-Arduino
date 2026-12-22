
#include "MocklwIP.h"

#include <lwip/dns.h>
#include <lwip/ip_addr.h>
#include <lwip/ip4_addr.h>
#include <lwip/ip6_addr.h>

#include "include/UdpContext.h"

#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <errno.h>

namespace
{

// implicitly assign to "link-local" address groups

const ip_addr_t         multicast_ip4_all = IPADDR4_INIT_BYTES(224, 0, 0, 1);
std::vector<ip4_addr_t> multicast_ip4 { *ip_2_ip4(&multicast_ip4_all) };

#if LWIP_IPV6
const ip_addr_t         multicast_ip6_all = IPADDR6_INIT_HOST(0xff020000UL, 0UL, 0UL, 1UL);
std::vector<ip6_addr_t> multicast_ip6 { *ip_2_ip6(&multicast_ip6_all) };
#endif

bool operator==(const ip4_addr_t& lhs, const ip4_addr_t& rhs)
{
    return ip4_addr_cmp(&lhs, &rhs);
}

#if LWIP_IPV6
bool operator==(const ip6_addr_t& lhs, const ip6_addr_t& rhs)
{
    return ip6_addr_cmp(&lhs, &rhs);
}
#endif

static void update_groups_flag()
{
#if LWIP_IPV6
    netif0_mcast = (multicast_ip6.size() > 0) || (multicast_ip4.size() > 0);
#else
    netif0_mcast = multicast_ip4.size() > 0;
#endif
}

template<typename T>
static void join_group(std::vector<T>& groups, const T& groupaddr)
{
    auto it = std::find_if(groups.begin(), groups.end(),
                           [&](const T& other)
                           {
                               return other == groupaddr;
                           });
    if (it == groups.end())
        groups.push_back(groupaddr);
    update_groups_flag();
}

template<typename T>
static void leave_group(std::vector<T>& groups, const T& groupaddr)
{
    auto it = std::remove_if(groups.begin(), groups.end(),
                             [&](const T& other)
                             {
                                 return other == groupaddr;
                             });
    if (it != groups.end())
        groups.erase(it);
    update_groups_flag();
}

}  // namespace

extern "C"
{
    extern const char*  netif0_name;
    extern unsigned int netif0_idx;

    bool netif0_mcast = false;

}  // extern "C"

bool mockUDPJoinMcast4(int fd)
{
    ip_mreq mreq {};

#if __APPLE__
    if (setsockopt(fd, IPPROTO_IP, IP_BOUND_IF, &netif0_idx, sizeof(netif0_idx)) == -1)
#else
    if (setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, netif0_name, strlen(netif0_name)) == -1)
#endif
    {
        mockerror("UDP multicast: can't setup bind/output on interface %s: %s\n", netif0_name,
                  strerror(errno));
        return false;
    }

    // TODO technically redundant, but useful in case of tracing
    // TODO already done at sock creation?
    in_addr netif0_inaddr;
    netif0_inaddr.s_addr = ip_2_ip4(&netif0->ip_addr)->addr;

    mreq.imr_interface = netif0_inaddr;

    if (setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &netif0_inaddr, sizeof(netif0_inaddr)) == -1)
    {
        mockerror("UDP multicast: can't setup bind/input on interface %s: %s\n", netif0_name,
                  strerror(errno));
        return false;
    }

    for (const auto& group : multicast_ip4)
    {
        mreq.imr_multiaddr.s_addr = group.addr;

        const char* ntop = nullptr;
        char        buf[INET_ADDRSTRLEN] {};
        ntop = inet_ntop(AF_INET, &mreq.imr_multiaddr, &buf[0], INET_ADDRSTRLEN);

        if (setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) < 0)
        {
            mockerror("can't join multicast group addr %s\n", ntop);
            return false;
        }
        else
            mockverbose("joined multicast group addr %s\n", ntop);
    }

    return true;
}

#if LWIP_IPV6
bool mockUDPJoinMcast6(int fd)
{
    ipv6_mreq mreq {};
    mreq.ipv6mr_interface = netif0_idx;

#if __APPLE__
    if (setsockopt(fd, IPPROTO_IPV6, IPV6_BOUND_IF, &netif0_idx, sizeof(idx)) == -1)
    {
        perror("setsockopt");
        return false;
    }
#endif

    for (const auto& group : multicast_ip6)
    {
        memcpy(&mreq.ipv6mr_multiaddr, &group.addr[0], sizeof(in6_addr));

        const char* ntop = nullptr;
        char        buf[INET6_ADDRSTRLEN] {};
        ntop = inet_ntop(AF_INET6, &mreq.ipv6mr_multiaddr, &buf[0], INET6_ADDRSTRLEN);

        if (setsockopt(fd, IPPROTO_IPV6, IPV6_JOIN_GROUP, &mreq, sizeof(mreq)) < 0)
        {
            mockerror("can't join multicast group addr %s on %s\n", ntop, netif0_name);
            return false;
        }
        else
            mockverbose("joined multicast group addr %s on %s\n", ntop, netif0_name);
    }

    return true;
}
#endif

extern "C"
{
    err_t igmp_joingroup(const ip4_addr_t*, const ip4_addr_t* groupaddr)
    {
        join_group(multicast_ip4, *groupaddr);
        return ERR_OK;
    }

    err_t igmp_joingroup_netif(netif*, const ip4_addr_t* groupaddr)
    {
        igmp_joingroup(nullptr, groupaddr);
        return ERR_OK;
    }

    err_t igmp_leavegroup_netif(netif*, const ip4_addr_t* groupaddr)
    {
        leave_group(multicast_ip4, *groupaddr);
        return ERR_OK;
    }

#if LWIP_IPV6
    err_t mld6_joingroup(const ip6_addr_t*, const ip6_addr_t* groupaddr)
    {
        join_group(multicast_ip6, *groupaddr);
        return ERR_OK;
    }

    err_t mld6_joingroup_netif(netif* netif, const ip6_addr_t* groupaddr)
    {
        mld6_joingroup(nullptr, groupaddr);
        return ERR_OK;
    }

    err_t mld6_leavegroup_netif(netif*, const ip6_addr_t* groupaddr)
    {
        leave_group(multicast_ip6, *groupaddr);
        return ERR_OK;
    }
#endif

    extern netif* netif0;
    extern netif* netif_list;

    err_t dhcp_renew(netif*)
    {
        return ERR_OK;
    }

    void sntp_setserver(u8_t, const ip_addr_t) { }

    const ip_addr_t* sntp_getserver(u8_t)
    {
        return IP_ADDR_ANY;
    }

    err_t etharp_request(struct netif*, const ip4_addr_t*)
    {
        return ERR_OK;
    }

    err_t igmp_start(struct netif*)
    {
        return ERR_OK;
    }

    struct netif* netif_get_by_index(u8_t idx)
    {
        for (auto* it = netif_list; it != nullptr; it = it->next)
        {
            if (idx == it->num)
                return it;
        }

        return nullptr;
    }

    void dns_setserver(u8_t, const ip_addr_t*) { }

    const ip_addr_t* dns_getserver(u8_t)
    {
        static ip_addr_t addr = ([]() {
            ip_addr_t tmp{};
            ip_addr_set_loopback_val(LWIP_IPV6, tmp);
            return tmp;
        })();
        return &addr;
    }

}  // extern "C"
