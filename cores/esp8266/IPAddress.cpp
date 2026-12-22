/*
 IPAddress.cpp - Base class that provides IPAddress
 Copyright (c) 2011 Adrian McEwen.  All right reserved.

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

#include <Arduino.h>
#include <IPAddress.h>
#include <Print.h>
#include <StreamString.h>

#include <lwip/ip_addr.h>

namespace esp8266::ipaddress {
namespace {

bool is_any(const ip_addr_t* addr) {
    return ip_addr_isany_val(*addr);
}

bool is_none(const ip_addr_t* addr) {
#if LWIP_IPV6
    if (IP_IS_V6_VAL(*addr) && ip6_addr_isipv4mappedipv6(ip_2_ip6(addr)))
        return ip_2_ip6(addr)->addr[3] == IPADDR_NONE;
    else
#endif
    if (IP_IS_V4_VAL(*addr))
        return ip_2_ip4(addr)->addr == IPADDR_NONE;

    return false;
}

bool is_set(const ip_addr_t* addr) {
    return !(is_any(addr) || is_none(addr));
}

size_t print_ip4(Print& p, const ip4_addr_t* addr) {
    const uint8_t vals[] {
        ip4_addr_get_byte(addr, 0),
        ip4_addr_get_byte(addr, 1),
        ip4_addr_get_byte(addr, 2),
        ip4_addr_get_byte(addr, 3),
    };

    return p.printf(PSTR("%hhu.%hhu.%hhu.%hhu"),
        vals[0], vals[1], vals[2], vals[3]);
}

#if LWIP_IPV6
size_t print_ip6(Print& p, const ip6_addr_t* addr) {
    size_t n = 0;
    int count0 = 0;

    if (ip6_addr_isipv4mappedipv6(addr)) {
        ip4_addr_t ip4;
        ip4.addr = addr->addr[3];
        n += p.print(F("::FFFF:"));
        n += print_ip4(p, &ip4);
        return n;
    }

    const uint16_t blocks[] {
        IP6_ADDR_BLOCK1(addr),
        IP6_ADDR_BLOCK2(addr),
        IP6_ADDR_BLOCK3(addr),
        IP6_ADDR_BLOCK4(addr),
        IP6_ADDR_BLOCK5(addr),
        IP6_ADDR_BLOCK6(addr),
        IP6_ADDR_BLOCK7(addr),
        IP6_ADDR_BLOCK8(addr),
    };

    for (size_t count = 0; count < std::size(blocks); ++count) {
        if (blocks[count] || count0 < 0) {
            n += p.printf_P(PSTR("%x"), blocks[count]);
            if (count0 > 0)  // no more hiding 0
                count0 = -8;
        } else
            count0++;
        if ((count != 7 && count0 < 2) || count0 == 7)
            n += p.print(':');
    }

    return n;
}
#endif

}
}  // namespace

IPAddress::IPAddress() :
    _ip(*IP_ANY_TYPE)  // lwIP's v4-or-v6 generic address
{}

IPAddress::IPAddress(const IPAddress& from) :
    _ip(from._ip)
{}

IPAddress::IPAddress(IPAddress&& from) :
    _ip(from._ip)
{}

IPAddress::IPAddress(const ipv4_addr_t& fw_addr) :
    _ip(IPADDR4_INIT(fw_addr.addr))
{}

IPAddress::IPAddress(uint8_t first_octet, uint8_t second_octet, uint8_t third_octet, uint8_t fourth_octet) :
    _ip(IPADDR4_INIT_BYTES(first_octet, second_octet, third_octet, fourth_octet))
{}

IPAddress::IPAddress(uint32_t address) :
    _ip(IPADDR4_INIT(address))
{}

bool IPAddress::fromString(const char *address) {
    if (!address || !*address)
        return false;

#if LWIP_IPV4 && LWIP_IPV6
    return fromString6(address) || fromString4(address);
#elif LWIP_IPV4
    return fromString4(address);
#endif
}

bool IPAddress::fromString4(const char *address) {
    ip4_addr_t tmp{};
    if (ip4addr_aton(address, &tmp) != 0) {
        ip_addr_copy_from_ip4(_ip, tmp);
        return true;
    }

    return false;
}

bool IPAddress::isSet() const {
    using namespace esp8266::ipaddress;
    return is_set(&_ip);
}

IPAddress& IPAddress::operator=(const uint8_t *address) {
    _ip = IPADDR4_INIT_BYTES(address[0], address[1], address[2], address[3]);
    return *this;
}

IPAddress& IPAddress::operator=(uint32_t value) {
    _ip = IPADDR4_INIT(PP_HTONL(value));
    return *this;
}

IPAddress& IPAddress::operator=(const ipv4_addr_t& addr) {
    _ip = IPADDR4_INIT(addr.addr);
    return *this;
}

bool IPAddress::operator==(const uint8_t* address) const {
    uint32_t value;
    memcpy_P(&value, address, sizeof(value));

    ip_addr_t tmp = IPADDR4_INIT(PP_HTONL(value));
    return ip_addr_cmp(&_ip, &tmp);
}

size_t IPAddress::printTo(Print& p) const {
    if (isSet()) {
        using namespace esp8266::ipaddress;
#if LWIP_IPV6
        if (isV6())
            return print_ip6(p, ip_2_ip6(&_ip));
#endif
        return print_ip4(p, ip_2_ip4(&_ip));
    }

    return p.print(F("(IP unset)"));
}

String IPAddress::toString() const
{
    StreamString sstr;
#if LWIP_IPV6
    if (isV6())
        sstr.reserve(IP6ADDR_STRLEN_MAX);
    else
#endif
        sstr.reserve(IP4ADDR_STRLEN_MAX);
    printTo(sstr);
    return sstr;
}

void IPAddress::clear() {
    _ip = *IP_ANY_TYPE;
}

bool IPAddress::isValid(const String& arg) {
	return IPAddress().fromString(arg);
}

bool IPAddress::isValid(const char* arg) {
	return IPAddress().fromString(arg);
}

/**************************************/

#if LWIP_IPV6

bool IPAddress::fromString6(const char *address) {
    ip6_addr_t tmp{};
    if (ip6addr_aton(address, &tmp) != 0) {
        setV6();
        ip_addr_copy_from_ip6(_ip, tmp);
        return true;
    }

    return false;
}

#endif
