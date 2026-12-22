/*
 Arduino emulation - UdpContext emulation - socket part
 Copyright (c) 2018 david gauchard. All rights reserved.

 Permission is hereby granted, free of charge, to any person obtaining a
 copy of this software and associated documentation files (the "Software"),
 to deal with the Software without restriction, including without limitation
 the rights to use, copy, modify, merge, publish, distribute, sublicense,
 and/or sell copies of the Software, and to permit persons to whom the
 Software is furnished to do so, subject to the following conditions:

 - Redistributions of source code must retain the above copyright notice,
   this list of conditions and the following disclaimers.

 - Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimers in the
   documentation and/or other materials provided with the distribution.

 - The names of its contributors may not be used to endorse or promote
   products derived from this Software without specific prior written
   permission.

 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 THE CONTRIBUTORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR
 OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 DEALINGS WITH THE SOFTWARE.
*/

#include <netinet/in.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <poll.h>
#include <fcntl.h>
#include <errno.h>
#include <assert.h>
#include <net/if.h>

#include <lwip/ip_addr.h>
#include <lwip/ip4_addr.h>
#include <lwip/ip6_addr.h>
#include <MocklwIP.h>

extern "C"
{
    extern const char*  netif0_name;
    extern unsigned int netif0_idx;

}  // extern "C"

namespace
{

sockaddr_storage prepare_sockaddr4(const ip_addr_t& addr, uint16_t port)
{
    sockaddr_storage out {};
    out.ss_family = AF_UNSPEC;

    switch (mockInetFamily(addr))
    {
    case AF_INET:
    {
        sockaddr_in tmp {};
        tmp.sin_family      = AF_INET;
        tmp.sin_addr.s_addr = ip_2_ip4(&addr)->addr;
        tmp.sin_port        = htons(port);
        memcpy(&out, &tmp, sizeof(tmp));
    }

    default:
        break;
    }

    return out;
}

#if LWIP_IPV6
sockaddr_storage prepare_sockaddr6(const ip_addr_t& addr, uint16_t port)
{
    sockaddr_storage out {};
    out.ss_family = AF_UNSPEC;

    const auto family = mockInetFamily(addr);
    switch (family)
    {
    case AF_INET:
    case AF_INET6:
    {
        sockaddr_in6 tmp {};
        tmp.sin6_family = AF_INET6;
        tmp.sin6_port   = htons(port);

        if (family == AF_INET)
        {
            const uint32_t mapped[] {
                0,
                0,
                htonl(0xffff),
                ip_2_ip4(&addr)->addr,
            };
            memcpy(&tmp.sin6_addr, &mapped, sizeof(in6_addr));
        }
        else
            memcpy(&tmp.sin6_addr, &ip_2_ip6(&addr)->addr[0], sizeof(in6_addr));

        if (IN6_IS_ADDR_LINKLOCAL(&tmp.sin6_addr))
            tmp.sin6_scope_id = netif0_idx;
        memcpy(&out, &tmp, sizeof(tmp));
        break;
    }
    }

    return out;
}
#endif

}  // namespace

int mockUDPSocket(int family)
{
    int fd;
    if ((fd = socket(family, SOCK_DGRAM, IPPROTO_UDP)) == -1)
    {
        mockerror("%d: UDP socket: %s", family, strerror(errno));
        exit(EXIT_FAILURE);
    }
    if (fcntl(fd, F_SETFL, O_NONBLOCK) == -1)
    {
        mockerror("%d: FCNTL: %s", family, strerror(errno));
        close(fd);
        exit(EXIT_FAILURE);
    }

    in_addr netif0_inaddr;
    netif0_inaddr.s_addr = ip_2_ip4(&netif0->ip_addr)->addr;
    if (setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &netif0_inaddr, sizeof(netif0_inaddr)) == -1)
        mockerror("IP_MULTICAST_IF failed\n");
    else
        mockverbose("IPV4 multicast for sock=%d via %s (%u)\n", fd, netif0_name, netif0_idx);

#if LWIP_IPV6
    if (setsockopt(fd, IPPROTO_IPV6, IPV6_MULTICAST_IF, &netif0_idx, sizeof(netif0_idx)) == -1)
        mockerror("IPV6_MULTICAST_IF failed\n");
    else
        mockverbose("IPV6 multicast for sock=%d via %s (%u)\n", fd, netif0_name, netif0_idx);
#endif

    mockverbose("UDP socket fd=%d family=%d\n", fd, family);
    return fd;
}

bool mockUDPListen(int sock, const ip_addr_t* addr, uint16_t port)
{
    int mockport;
    int optval;

    mockport = mockPortShift(port);

    optval = 1;
    if (setsockopt(sock, SOL_SOCKET, SO_REUSEPORT, &optval, sizeof(optval)) == -1)
        perror(MOCK "SO_REUSEPORT");
    if (setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval)) == -1)
        perror(MOCK "SO_REUSEADDR");

#if LWIP_IPV6
    if (IP_IS_ANY_TYPE_VAL(*addr))
    {
        optval = 0;
        if (setsockopt(sock, IPPROTO_IPV6, IPV6_V6ONLY, &optval, sizeof(optval)) < 0)
            mockerror("IPV6_ONLY failed\n");
        else
            mockverbose("UDP server accepts IPV4MAPPED peers\n");
    }
#endif

    sockaddr_storage servaddr {};
#if LWIP_IPV6
    if (ip_addr_isany_val(*addr) || IP_IS_V6_VAL(*addr))
    {
        sockaddr_in6 tmp {};
        tmp.sin6_family = AF_INET6;
        memcpy(&tmp.sin6_addr, &ip_2_ip6(addr)->addr[0], sizeof(in6_addr));
        tmp.sin6_port = htons(mockport);
        memcpy(&servaddr, &tmp, sizeof(tmp));
    }
    else if (IP_IS_V4_VAL(*addr))
#else
    if (IP_IS_V4_VAL(*addr))
#endif
    {
        sockaddr_in tmp {};
        tmp.sin_family = AF_INET;
        memcpy(&tmp.sin_addr, &ip_2_ip4(addr)->addr, sizeof(in_addr));
        tmp.sin_port = htons(mockport);
        memcpy(&servaddr, &tmp, sizeof(tmp));
    }

    if (bind(sock, reinterpret_cast<const sockaddr*>(&servaddr), sizeof(servaddr)) < 0)
    {
        mockerror("UDP bind on port %d failed: %s\n", mockport, strerror(errno));
        return false;
    }
    else
        mockverbose("UDP %s server on port %d (sock=%d)\n", mockFamilyName(*addr), mockport, sock);

    return true;
}

size_t mockUDPFillInBuf(int sock, char* ccinbuf, size_t& ccinbufsize, ip_addr_t& addr,
                        uint16_t& port, const char* __func, int __line)
{
    sockaddr_storage addrbuf;
    socklen_t        addrbufsize = std::min((socklen_t)sizeof(addrbuf), (socklen_t)16);

    size_t  maxread = CCBUFSIZE - ccinbufsize;
    ssize_t ret = ::recvfrom(sock, ccinbuf + ccinbufsize, maxread, 0 /*flags*/, (sockaddr*)&addrbuf,
                             &addrbufsize);
    if (ret == -1)
    {
        if (errno != EAGAIN)
            mockerror("%s:%d: filling buffer for %zd bytes: %s\n", __func, __line, maxread,
                      strerror(errno));
        ret = 0;
    }

    if (ret > 0)
    {
        if (addrbuf.ss_family == AF_INET6)
        {
            sockaddr_in6 tmp;
            memcpy(&tmp, &addrbuf, sizeof(tmp));
            if (IN6_IS_ADDR_V4MAPPED(&tmp.sin6_addr))  // lwIP behaviour, hide that mapping happens
                addr = IPADDR4_INIT(tmp.sin6_addr.s6_addr32[3]);
            else
                addr = IPADDR6_INIT(tmp.sin6_addr.s6_addr32[0], tmp.sin6_addr.s6_addr32[1],
                                    tmp.sin6_addr.s6_addr32[2], tmp.sin6_addr.s6_addr32[3]);
            port = ntohs(tmp.sin6_port);
        }
        else if (addrbuf.ss_family == AF_INET)
        {
            sockaddr_in tmp;
            memcpy(&tmp, &addrbuf, sizeof(tmp));
            addr = IPADDR4_INIT(tmp.sin_addr.s_addr);
            port = ntohs(tmp.sin_port);
        }
        else
        {
            mockerror("TODO: unknown family=%d\n", addrbuf.ss_family);
            exit(EXIT_FAILURE);
        }
    }

    return ccinbufsize += ret;
}

size_t mockUDPPeekBytes(int, char* dst, size_t offset, size_t usersize, int, char* ccinbuf,
                        size_t& ccinbufsize)
{
    if (offset + usersize > CCBUFSIZE)
        mockerror("CCBUFSIZE(%d) should be increased by %zd bytes (-> %zd)\n", CCBUFSIZE,
                  offset + usersize - CCBUFSIZE, offset + usersize);

    size_t retsize = 0;
    if (ccinbufsize)
    {
        // data already buffered
        retsize = usersize;
        if (retsize > ccinbufsize)
            retsize = ccinbufsize;
    }
    memcpy(dst, ccinbuf + offset, retsize);
    return retsize;
}

size_t mockUDPWrite(int sock, const uint8_t* data, size_t size, int, const ip_addr_t* src,
                    const ip_addr_t* dst, uint16_t port, const char* __func, int __line)
{
    sockaddr_storage peer {};
#if LWIP_IPV6
    if (IP_IS_V6_VAL(*dst))
        peer = prepare_sockaddr6(*dst, port);
    else if (IP_IS_V4_VAL(*dst))
        if (IP_IS_ANY_TYPE_VAL(*src) || IP_IS_V6_VAL(*src))
            peer = prepare_sockaddr6(*dst, port);
        else
            peer = prepare_sockaddr4(*dst, port);
#else
    if (IP_IS_V4_VAL(*dst))
        peer = prepare_sockaddr4(*dst, port);
#endif
    else
        return 0;

    int ret;

    if ((ret = ::sendto(sock, data, size, 0 /*flags*/, reinterpret_cast<const sockaddr*>(&peer),
                        sizeof(peer)))
        < 0)
    {
        mockerror("%s:%d: sendto(%d): %s\n", __func, __line, sock, strerror(errno));
        return 0;
    }

    return size;
}
