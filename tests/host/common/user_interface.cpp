/*
    Arduino emulation - espressif sdk host implementation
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

#include <stdlib.h>
#include <stdio.h>
#include <sys/types.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <string.h>
#include <arpa/inet.h>

#include "MocklwIP.h"
#include <lwip/ip_addr.h>
#include <lwip/netif.h>

extern "C"
{
#include "user_interface.h"

    uint8 wifi_get_opmode(void)
    {
        return STATION_MODE;
    }

    phy_mode_t wifi_get_phy_mode(void)
    {
        return PHY_MODE_11N;
    }

    uint8 wifi_get_channel(void)
    {
        return 1;
    }

    uint8 wifi_station_get_current_ap_id(void)
    {
        return 0;
    }

    station_status_t wifi_station_get_connect_status(void)
    {
        return STATION_GOT_IP;
    }

    uint8 wifi_station_get_auto_connect(void)
    {
        return 1;
    }

    bool wifi_station_get_config(station_config* config)
    {
        const char ssid[] = "emulated-ssid";
        memcpy(&config->ssid[0], &ssid[0], sizeof(ssid));

        const char psk[] = "emulated-ssid-password";
        memcpy(&config->password[0], &psk[0], sizeof(psk));

        config->bssid_set = 0;
        for (int i = 0; i < 6; i++)
            config->bssid[i] = i;
        config->threshold.rssi     = 1;
        config->threshold.authmode = AUTH_WPA_PSK;
#if (NONOSDK >= (0x30000))
        config->open_and_wep_mode_disable = true;
#endif
#if (NONOSDK >= (0x30200))
        config->channel          = 1;
        config->all_channel_scan = true;
#endif
        return true;
    }

    void wifi_fpm_close(void) { }

    sint8 wifi_fpm_do_sleep(uint32 sleep_time_in_us)
    {
        usleep(sleep_time_in_us);
        return 1;
    }

    void wifi_fpm_do_wakeup(void) { }

    void wifi_fpm_open(void) { }

    void wifi_fpm_set_sleep_type(sleep_type_t type)
    {
        (void)type;
    }

    bool wifi_get_ip_info(uint8, ip_info* info)
    {
        // emulate wifi_get_ip_info()
        // ignore if_index

        if (info)
        {
            info->ip.addr      = ip_2_ip4(&netif0->ip_addr)->addr;
            info->netmask.addr = ip_2_ip4(&netif0->netmask)->addr;
            info->gw.addr      = ip_2_ip4(&netif0->gw)->addr;
        }

        return true;
    }

    uint8 wifi_get_listen_interval(void)
    {
        return 1;
    }

    extern netif netif_git[2];

    bool wifi_get_macaddr(uint8 if_index, uint8* macaddr)
    {
        const uint8_t* src = nullptr;
        switch (if_index)
        {
        case STATION_IF:
        case SOFTAP_IF:
            src = &netif_git[if_index].hwaddr[0];
            break;
        }

        if (src)
            memcpy(macaddr, src, sizeof(netif::hwaddr));
        return src != nullptr;
    }

    uint8 wifi_get_opmode_default(void)
    {
        return STATION_MODE;
    }

#if (NONOSDK >= (0x30000))

    sleep_level_t wifi_get_sleep_level(void)
    {
        return MIN_SLEEP_T;
    }

#endif  // nonos-sdk-pre-3

    sleep_type_t wifi_get_sleep_type(void)
    {
        return NONE_SLEEP_T;
    }

    bool wifi_set_channel(uint8)
    {
        return true;
    }

    void wifi_set_event_handler_cb(wifi_event_handler_cb_t)
    {
        mockverbose("TODO %s\n", __PRETTY_FUNCTION__);
    }

    bool wifi_set_ip_info(uint8 if_index, struct ip_info* info)
    {
        (void)if_index;
        (void)info;
        return false;
    }

    bool wifi_set_listen_interval(uint8 interval)
    {
        (void)interval;
        return true;
    }

    bool wifi_set_opmode(uint8 opmode)
    {
        return opmode == STATION_MODE || opmode == STATIONAP_MODE;
    }

    bool wifi_set_opmode_current(uint8 opmode)
    {
        return opmode == STATION_MODE || opmode == STATIONAP_MODE;
    }

    bool wifi_set_phy_mode(phy_mode_t mode)
    {
        (void)mode;
        return true;
    }

#if (NONOSDK >= (0x30000))

    bool wifi_set_sleep_level(sleep_level_t level)
    {
        (void)level;
        return true;
    }

#endif

    bool wifi_set_sleep_type(sleep_type_t type)
    {
        (void)type;
        return true;
    }

    bool wifi_station_connect(void)
    {
        return true;
    }

    bool wifi_station_dhcpc_start(void)
    {
        return true;
    }

    bool wifi_station_dhcpc_stop(void)
    {
        return true;
    }

    bool wifi_station_disconnect(void)
    {
        return true;
    }

    bool wifi_station_get_config_default(struct station_config* config)
    {
        return wifi_station_get_config(config);
    }

    extern "C" char* wifi_station_hostname;  // exists in nonosdk
    char             wifi_station_hostname_str[33] = "esposix";
    char*            wifi_station_hostname         = wifi_station_hostname_str;

    const char* wifi_station_get_hostname(void)
    {
        return wifi_station_hostname;
    }

    bool wifi_station_get_reconnect_policy()
    {
        return true;
    }

    sint8 wifi_station_get_rssi(void)
    {
        return 5;
    }

    bool wifi_station_set_auto_connect(uint8 set)
    {
        return set != 0;
    }

    bool wifi_station_set_config(struct station_config* config)
    {
        (void)config;
        return true;
    }

    bool wifi_station_set_config_current(struct station_config* config)
    {
        (void)config;
        return true;
    }

    bool wifi_station_set_hostname(const char* name)
    {
        (void)name;
        return true;
    }

    bool wifi_station_set_reconnect_policy(bool set)
    {
        (void)set;
        return true;
    }

    void system_phy_set_max_tpw(uint8 max_tpw)
    {
        (void)max_tpw;
    }

    bool wifi_softap_get_config(softap_config* config)
    {
        const char ssid[] = "apssid";
        memcpy(&config->ssid[0], &ssid[0], sizeof(ssid));
        config->ssid_len = sizeof(ssid) - 1;

        const char psk[] = "appasswd";
        memcpy(&config->password[0], &psk[0], sizeof(psk));

        config->channel         = 1;
        config->authmode        = AUTH_WPA2_PSK;
        config->ssid_hidden     = 0;
        config->max_connection  = 4;
        config->beacon_interval = 100;

        return true;
    }

    bool wifi_softap_get_config_default(struct softap_config* config)
    {
        return wifi_softap_get_config(config);
    }

    uint8 wifi_softap_get_station_num(void)
    {
        return 2;
    }

    bool wifi_softap_set_config(struct softap_config* config)
    {
        (void)config;
        return true;
    }

    bool wifi_softap_set_config_current(struct softap_config* config)
    {
        (void)config;
        return true;
    }

    bool wifi_station_scan(struct scan_config* config, scan_done_cb_t cb)
    {
        (void)config;
        cb(nullptr, FAIL);
        return false;
    }

    uint32_t core_version = 1;

    ///////////////////////////////////////
    // not user_interface

    void ets_isr_mask(int intr)
    {
        (void)intr;
    }

    void ets_isr_unmask(int intr)
    {
        (void)intr;
    }

#include <smartconfig.h>
    bool smartconfig_start(sc_callback_t cb, ...)
    {
        // XXXFIXME ... -> ptr
        cb(SC_STATUS_LINK, NULL);
        return true;
    }

    bool smartconfig_stop(void)
    {
        return true;
    }

    sleep_type_t wifi_fpm_get_sleep_type(void)
    {
        return NONE_SLEEP_T;
    }

}  // extern "C"
