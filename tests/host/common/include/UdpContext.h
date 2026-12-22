/*
    UdpContext.h - emulation of UDP connection handling on top of lwIP

    Copyright (c) 2014 Ivan Grokhotkov. All rights reserved.
    This file is part of the esp8266 core for Arduino environment.

    This library is free software; you can redistribute it and/or
    modify it under the terms of the GNU Lesser General Public
    License as published by the Free Software Foundation; either
    version 2.1 of the License, or (at your option) any later version.

    This library is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
    Lesser General Public License for more details.

    You should have received a copy of the GNU Lesser General Public
    License along with this library; if not, write to the Free Software
    Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
*/
#ifndef UDPCONTEXT_H
#define UDPCONTEXT_H

#include <ifaddrs.h>
#include <net/if.h>
#include <sys/socket.h>

#include <cstring>
#include <functional>

#include <MocklwIP.h>
#include <PolledTimeout.h>

#include <lwip/ip6_addr.h>
#include <lwip/ip_addr.h>

#include <Stream.h>
#include <IPAddress.h>

class UdpContext;

#define GET_IP_HDR(pb) reinterpret_cast<ip_hdr*>(((uint8_t*)((pb)->payload)) - UDP_HLEN - IP_HLEN);
#define GET_UDP_HDR(pb) reinterpret_cast<udp_hdr*>(((uint8_t*)((pb)->payload)) - UDP_HLEN);

extern "C"
{
    extern netif*       netif0;
    extern const char*  netif0_name;
    extern unsigned int netif0_idx;
    extern bool         netif0_mcast;

}  // extern "C"

class UdpContext
{
public:
    using rxhandler_t = std::function<void()>;

    UdpContext() = default;
    ~UdpContext()
    {
        disconnect();
    }

    void ref()
    {
        ++_refcnt;
    }

    void unref()
    {
        if (--_refcnt == 0)
        {
            delete this;
        }
    }

    bool connect(const ip_addr_t* addr, uint16_t port)
    {
        if (_sock == -1)
            _sock = mockUDPSocket(mockInetFamily(*addr));
        _dst     = *addr;
        _dstport = port;
        return true;
    }

    bool listen(const ip_addr_t* addr, uint16_t port)
    {
        auto family = mockInetFamily(*addr);
        if (_sock == -1)
            _sock = mockUDPSocket(family);
        bool ret = mockUDPListen(_sock, addr, port);
        if (ret)
            _sock_addr = *addr;
        if (ret)
            ret = mock_join_multicast(family);
        mockUDPAdd(_sock, this);

        return ret;
    }

    void disconnect()
    {
        if (_sock >= 0)
        {
            close(_sock);
            mockUDPRemove(_sock);
        }
        _sock = -1;
    }

    // there is only one netif, any context is already implicitly bound to it
    void setMulticastInterface(const ip_addr_t& addr)
    {
        mockverbose("TODO %s addr=%s\n", __PRETTY_FUNCTION__, IPAddress(addr).toString().c_str());
    }

    void setMulticastInterface(netif* netif)
    {
        mockverbose("TODO %s netif=%c%c%hhu\n", __PRETTY_FUNCTION__, netif->name[0], netif->name[1],
                    netif->num);
    }

    void setMulticastTTL(int ttl)
    {
        mockverbose("TODO %s ttl=%d\n", __PRETTY_FUNCTION__, ttl);
    }

    netif* getInputNetif() const
    {
        return netif0;
    }

    // warning: handler is called from tcp stack context
    // esp_yield and non-reentrant functions which depend on it will fail
    void onRx(rxhandler_t handler)
    {
        _on_rx = handler;
    }

    size_t getSize()
    {
        return _inbufsize - _inoffset;
    }

    size_t tell() const
    {
        return _inoffset;
    }

    void seek(const size_t pos)
    {
        if (!isValidOffset(pos))
        {
            mockverbose("UDPContext::seek too far (%zd >= %zd)\n", pos, _inbufsize);
            exit(EXIT_FAILURE);
        }
        _inoffset = pos;
    }

    bool isValidOffset(const size_t pos) const
    {
        return pos <= _inbufsize;
    }

    IPAddress getRemoteAddress() const
    {
        return _dst;
    }

    uint16_t getRemotePort() const
    {
        return _dstport;
    }

    IPAddress getDestAddress() const
    {
        mockverbose("TODO %s\n", __PRETTY_FUNCTION__);
        return IPAddress();
    }

    uint16_t getLocalPort() const;

    bool next()
    {
        _inbufsize = 0;
        _inoffset  = 0;
        mockUDPFillInBuf(_sock, _inbuf, _inbufsize, _dst, _dstport);
        return _inbufsize > 0;
    }

    int read()
    {
        char c;
        if (auto ret = read(&c, 1); ret == 1)
            return static_cast<int>(static_cast<unsigned char>(c));
        return -1;
    }

    size_t read(char* dst, size_t size)
    {
        //return mockUDPRead(_sock, dst, size, _timeout_ms, _inbuf, _inbufsize);
        const auto ret
            = mockUDPPeekBytes(_sock, dst, _inoffset, size, _timeout_ms, _inbuf, _inbufsize);
        _inoffset += ret;
        return ret;
    }

    int peek()
    {
        char c;
        if (auto ret = mockUDPPeekBytes(_sock, &c, _inoffset, 1, _timeout_ms, _inbuf, _inbufsize);
            ret == 1)
            return static_cast<int>(static_cast<unsigned char>(c));
        return -1;
    }

    void flush()
    {
        // mockverbose("UdpContext::flush() does not follow arduino's flush concept\n");
        // exit(EXIT_FAILURE);
        //  would be:
        _inbufsize = 0;
    }

    size_t append(const char* data, size_t size)
    {
        if (size + _outbufsize > sizeof _outbuf)
        {
            mockverbose("UdpContext::append: increase CCBUFSIZE (%d -> %zd)\n", CCBUFSIZE,
                        (size + _outbufsize));
            exit(EXIT_FAILURE);
        }

        memcpy(_outbuf + _outbufsize, data, size);
        _outbufsize += size;
        return size;
    }

    err_t trySend(const ip_addr_t* addr = nullptr, uint16_t port = 0, bool keepBuffer = true)
    {
        auto*    src     = _sock != -1 ? &_sock_addr : IP_ADDR_ANY;
        auto*    dst     = addr ? addr : &_dst;
        uint16_t dstport = port ?: _dstport;
        size_t   wrt = mockUDPWrite(_sock, (const uint8_t*)_outbuf, _outbufsize, _timeout_ms, src,
                                    dst, dstport);
        err_t    ret = _outbufsize ? ERR_OK : ERR_ABRT;
        if (!keepBuffer || wrt == _outbufsize)
            cancelBuffer();
        return ret;
    }

    void cancelBuffer()
    {
        _outbufsize = 0;
    }

    bool send(const ip_addr_t* addr = nullptr, uint16_t port = 0)
    {
        return trySend(addr, port, false) == ERR_OK;
    }

    bool sendTimeout(const ip_addr_t* addr, uint16_t port,
                     esp8266::polledTimeout::oneShotFastMs::timeType timeoutMs)
    {
        err_t                                 err;
        esp8266::polledTimeout::oneShotFastMs timeout(timeoutMs);
        while (((err = trySend(addr, port)) != ERR_OK) && !timeout)
            delay(0);
        if (err != ERR_OK)
            cancelBuffer();
        return err == ERR_OK;
    }

    // manual polling
    void mock_cb()
    {
        if (_on_rx)
            _on_rx();
    }

    // lwip api binds to specific netif, not individual socket(s)
    // whenever igmp or mld group is joined, groups are applied to *every* udpcontext
    bool mock_join_multicast(int family)
    {
        bool ret = true;

        if (netif0_mcast)
        {
            if (family == AF_INET)
                ret = mockUDPJoinMcast4(_sock);
#if LWIP_IPV6
            else if (family == AF_INET6)
                ret = mockUDPJoinMcast6(_sock) && mockUDPJoinMcast4(_sock);
#endif
        }

        return ret;
    }

private:
    int       _sock = -1;
    ip_addr_t _sock_addr;

    rxhandler_t _on_rx;
    int         _refcnt = 0;

    ip_addr_t _dst = *IP_ADDR_ANY;
    uint16_t  _dstport {};

    char   _inbuf[CCBUFSIZE];
    size_t _inbufsize = 0;
    size_t _inoffset  = 0;
    char   _outbuf[CCBUFSIZE];
    size_t _outbufsize = 0;

    int _timeout_ms = 0;
};

extern "C"
{
}  // extern "C"

#endif  // UDPCONTEXT_H
