
#ifndef __MOCKLWIP_H
#define __MOCKLWIP_H

extern "C"
{
#include <user_interface.h>
#include <lwip/init.h>
#include <lwip/netif.h>

    extern netif*   netif0;
    extern bool     netif0_mcast;
    extern uint32_t netif0_mcast_address;

}  // extern "C"

#include <sys/socket.h>

// shift everything below IPPORT_RESERVED
inline int mockPortShift(uint16_t port)
{
    if (port < 1024)
        port += mock_port_shifter;
    return port;
}

// TODO v6 always works?
inline int mockInetFamily(const ip_addr_t& addr)
{
    if (ip_addr_isany_val(addr))
#if LWIP_IPV6
        return AF_INET6;

    if (IP_IS_V6_VAL(addr))
        return AF_INET6;
#else
        return AF_INET;
#endif

    if (IP_IS_V4_VAL(addr))
        return AF_INET;

    return AF_UNSPEC;
}

inline const char* mockFamilyName(const ip_addr_t& addr)
{
    const char* p = "(unknown)";
    if (ip_addr_isany_val(addr))
        p = "IPV46";
    else if (IP_IS_V6_VAL(addr))
        p = "IPV6";
    else if (IP_IS_V4_VAL(addr))
        p = "IPV4";

    return p;
}

#if LWIP_IPV6
inline const char* mockFamilyName(const ip6_addr_t& addr)
{
    return ip6_addr_isany_val(addr) ? "IPV46" : "IPV6";
}
#endif

// tcp
int     mockSockSetup(int sock);
int     mockConnect(const ip_addr_t* addr, int& sock, int port);
ssize_t mockFillInBuf(int sock, char* ccinbuf, size_t& ccinbufsize);
ssize_t mockPeekBytes(int sock, char* dst, size_t size, int timeout_ms, char* buf, size_t& bufsize);
ssize_t mockRead(int sock, char* dst, size_t size, int timeout_ms, char* buf, size_t& bufsize);
ssize_t mockWrite(int sock, const uint8_t* data, size_t size, int timeout_ms);
int     serverAccept(int sock);

// udp
int mockUDPSocket(int family);

bool mockUDPJoinMcast4(int sock);
bool mockUDPJoinMcast6(int sock);
bool mockUDPListen(int sock, const ip_addr_t* dstaddr, uint16_t port);

size_t mockUDPFillInBuf(int sock, char* ccinbuf, size_t& ccinbufsize, ip_addr_t& addr,
                        uint16_t& port, const char* = __builtin_FUNCTION(), int = __builtin_LINE());
size_t mockUDPPeekBytes(int sock, char* dst, size_t offset, size_t usersize, int timeout_ms,
                        char* ccinbuf, size_t& ccinbufsize);
size_t mockUDPWrite(int sock, const uint8_t* data, size_t size, int timeout_ms,
                    const ip_addr_t* src, const ip_addr_t* dst, uint16_t port,
                    const char* = __builtin_FUNCTION(), int = __builtin_LINE());

class UdpContext;
void mockUDPAdd(int sock, UdpContext* udp = nullptr);

void mockUDPCheck();
void mockUDPStop();

#endif  // __MOCKLWIP_H
