/*
 Arduino emulation - WiFiServer socket side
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

#include <WiFiServer.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <poll.h>
#include <unistd.h>
#include <fcntl.h>

#include <MocklwIP.h>

#define int2pcb(x) ((tcp_pcb*)(intptr_t)(x))
#define pcb2int(x) ((int)(intptr_t)(x))

extern "C"
{
    extern const char*  netif0_name;
    extern unsigned int netif0_idx;

}  // extern "C"

// host socket internal side of WiFiServer

int serverAccept(int srvsock)
{
    int              clisock;
    socklen_t        n;
    sockaddr_storage client;
    n = sizeof(client);
    if ((clisock = accept(srvsock, (struct sockaddr*)&client, &n)) == -1)
    {
        perror(MOCK "accept()");
        exit(EXIT_FAILURE);
    }
    return mockSockSetup(clisock);
}

void WiFiServer::begin(uint16_t port)
{
    return begin(port, !0);
}

void WiFiServer::begin(uint16_t port, uint8_t backlog)
{
    if (!backlog)
        return;
    _port = port;
    begin();
}

static int tcp_bind_addr4(const ip4_addr_t* addr, uint16_t port)
{
    int fd;

    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
    {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    int optval = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &optval, sizeof(optval)) < 0)
        perror(MOCK "SO_REUSEPORT");
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval)) < 0)
        perror(MOCK "SO_REUSEADDR");

    sockaddr_in inaddr {};
    inaddr.sin_family      = AF_INET;
    inaddr.sin_addr.s_addr = addr->addr;
    inaddr.sin_port        = htons(port);

    if (bind(fd, (struct sockaddr*)&inaddr, sizeof(inaddr)) < 0)
    {
        perror("bind");
        close(fd);
        exit(EXIT_FAILURE);
    }
    else
        mockverbose("TCP IPv4 server on port %hu (sock=%d)\n", port, fd);

    return fd;
}

#if LWIP_IPV6
static int tcp_bind_addr6(const ip6_addr_t* addr, uint16_t port)
{
    int fd;

    fd = socket(AF_INET6, SOCK_STREAM, 0);
    if (fd < 0)
    {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    int optval = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &optval, sizeof(optval)) < 0)
        perror(MOCK "SO_REUSEPORT");
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval)) < 0)
        perror(MOCK "SO_REUSEADDR");

    if (ip6_addr_isany_val(*addr))
    {
        optval = 0;
        if (setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &optval, sizeof(optval)) < 0)
            perror("setsockopt IPV6_V6ONLY");
        else
            mockverbose("TCP server accepts IPV4MAPPED peers\n");
    }

    sockaddr_in6 s_addr {};
    s_addr.sin6_family = AF_INET6;
    s_addr.sin6_port   = htons(port);
    memcpy(&s_addr.sin6_addr, &addr->addr[0], sizeof(sockaddr_in6::sin6_addr));
    if (IN6_IS_ADDR_LINKLOCAL(&s_addr.sin6_addr))
        s_addr.sin6_scope_id = netif0_idx;

    if (bind(fd, (struct sockaddr*)&s_addr, sizeof(s_addr)) < 0)
    {
        perror("bind");
        close(fd);
        exit(EXIT_FAILURE);
    }
    else
    {
        mockverbose("TCP %s server on port %hu (sock=%d)\n", mockFamilyName(*addr), port, fd);
    }

    return fd;
}
#endif

static int tcp_bind_any(uint16_t port)
{
#if LWIP_IPV6
    return tcp_bind_addr6(ip_2_ip6(&ip6_addr_any), port);
#else
    return tcp_bind_addr4(ip_2_ip4(&ip_addr_any), port);
#endif
}

static int tcp_bind_netif0(const ip_addr_t* addr, uint16_t port)
{
    if (ip_addr_isany_val(*addr))
        return tcp_bind_any(port);

#if LWIP_IPV6
    if (IP_IS_V6(addr))
        return tcp_bind_addr6(ip_2_ip6(addr), port);
#endif

    if (IP_IS_V4(addr))
        return tcp_bind_addr4(ip_2_ip4(addr), port);

    return -1;
}

void WiFiServer::begin()
{
    const auto mockport = mockPortShift(_port);
    const auto sock     = tcp_bind_netif0(_addr, mockport);
    if (listen(sock, 1) == -1)
    {
        perror(MOCK "listen()");
        exit(EXIT_FAILURE);
    }

    // track fd as-if its a pointer
    _listen_pcb = int2pcb(sock);
}

bool WiFiServer::hasClient()
{
    pollfd p;
    p.fd     = pcb2int(_listen_pcb);
    p.events = POLLIN;
    return ::poll(&p, 1, 0) && p.revents == POLLIN;
}

void WiFiServer::close()
{
    if (pcb2int(_listen_pcb) >= 3)  // 0=stdin 1=stdout 2=stderr
        ::close(pcb2int(_listen_pcb));
    _listen_pcb = int2pcb(-1);
}

void WiFiServer::stop()
{
    close();
}

size_t WiFiServer::hasClientData()
{
    // Trivial Mocking:
    // There is no waiting list of clients in this trivial mocking code,
    // so the code has to act as if the tcp backlog list is full,
    // and nothing is known about potential further clients.
    // It could be implemented by accepting new clients and store their data until the current one
    // is closed.
    return 0;
}

bool WiFiServer::hasMaxPendingClients()
{
    // Mocking code does not consider the waiting client list,
    // so it will return ::hasClient() here meaning:
    // - our waiting client list does not exist
    // - we consider pending number is max if a new client is waiting
    //   or not max if there's no new client.
    return hasClient();
}
