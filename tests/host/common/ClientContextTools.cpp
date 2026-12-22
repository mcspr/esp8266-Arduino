/*
 Arduino emulation - part of ClientContext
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

#include <lwip/def.h>
#include <lwip/tcp.h>
#include <lwip/dns.h>
#include <lwip/err.h>
#include <lwip/ip_addr.h>
#include <WiFiClient.h>
#include <include/ClientContext.h>

#include <netdb.h>  // gethostbyname
#include <sys/socket.h>

err_t dns_gethostbyname_addrtype(const char* hostname, ip_addr_t* addr, dns_found_callback, void*,
                                 u8 type)
{
    addrinfo hints {};

    switch (type)
    {
    case LWIP_DNS_ADDRTYPE_IPV4:
        hints.ai_family = AF_INET;
        break;

    case LWIP_DNS_ADDRTYPE_IPV6:
        hints.ai_family = AF_INET6;
        break;

    case LWIP_DNS_ADDRTYPE_IPV4_IPV6:
    case LWIP_DNS_ADDRTYPE_IPV6_IPV4:
        hints.ai_family = AF_UNSPEC;
        break;
    }

    hints.ai_socktype = SOCK_STREAM;

    addrinfo* res;
    int       ret = getaddrinfo(hostname, nullptr, &hints, &res);
    if (ret != 0)
        return ERR_TIMEOUT;

    int families[] = { AF_INET6, AF_INET };
    if (type == LWIP_DNS_ADDRTYPE_IPV4_IPV6)
        std::swap(families[0], families[1]);

    ret = ERR_VAL;

    for (auto family : families)
    {
        for (addrinfo* p = res; p != nullptr; p = p->ai_next)
        {
            if (p->ai_family == family)
            {
                switch (family)
                {
                case AF_INET:
                    IP_SET_TYPE(addr, IPADDR_TYPE_V4);
                    memcpy(&ip_2_ip4(addr)->addr, &((struct sockaddr_in*)p->ai_addr)->sin_addr,
                           sizeof(in_addr));
                    break;

#if LWIP_IPV6
                case AF_INET6:
                    IP_SET_TYPE(addr, IPADDR_TYPE_V6);
                    memcpy(&ip_2_ip6(addr)->addr, &((struct sockaddr_in6*)p->ai_addr)->sin6_addr,
                           sizeof(in6_addr));
                    break;
#endif
                }

                ret = ERR_OK;
                goto loop_break;
            }
        }
    }

loop_break:
    return ret;
}

err_t dns_gethostbyname_addrtype(const char* hostname, ip_addr_t* addr, dns_found_callback found,
                                 void* callback_arg)
{
    return dns_gethostbyname_addrtype(hostname, addr, found, callback_arg,
                                      LWIP_DNS_ADDRTYPE_DEFAULT);
}

static struct tcp_pcb mock_tcp_pcb;
tcp_pcb*              tcp_new(void)
{
    // this is useless
    // ClientContext is setting the source port and we don't care here
    return &mock_tcp_pcb;
}
