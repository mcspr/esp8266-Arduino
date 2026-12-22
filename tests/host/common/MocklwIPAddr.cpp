
#include "MocklwIP.h"

#include <lwip/ip_addr.h>

#include <netinet/in.h>
#include <netdb.h>


extern "C"
{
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
