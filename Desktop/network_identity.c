#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#elif defined(__APPLE__)
#include <SystemConfiguration/SystemConfiguration.h>
#include <net/if.h>
#endif
#include "network_identity.h"
#include "protocol.h"
#include <string.h>

static void adapter_free(gpointer data)
{
    NetworkAdapter *adapter=data;
    g_free(adapter->name); g_free(adapter);
}

#ifdef __APPLE__
static char *cf_string(CFStringRef value)
{
    if (!value) return NULL;
    CFIndex capacity=CFStringGetMaximumSizeForEncoding(CFStringGetLength(value),kCFStringEncodingUTF8)+1;
    char *text=g_malloc((gsize)capacity);
    if (!CFStringGetCString(value,text,capacity,kCFStringEncodingUTF8)) { g_free(text); return NULL; }
    return text;
}
#endif

GPtrArray *network_adapters(GError **error)
{
    GPtrArray *adapters=g_ptr_array_new_with_free_func(adapter_free);
#ifdef _WIN32
    PMIB_IF_TABLE2 table=NULL;
    ULONG result=GetIfTable2(&table);
    if (result!=NO_ERROR) {
        g_set_error(error,g_quark_from_static_string("network-identity"),(gint)result,
                    "Windows could not list Ethernet adapters (error %lu).",(unsigned long)result);
        g_ptr_array_unref(adapters); return NULL;
    }
    for (ULONG i=0;i<table->NumEntries;i++) {
        MIB_IF_ROW2 *row=&table->Table[i];
        if (row->Type!=IF_TYPE_ETHERNET_CSMACD || !row->InterfaceAndOperStatusFlags.HardwareInterface ||
            row->InterfaceAndOperStatusFlags.FilterInterface || row->PhysicalAddressLength!=6) continue;
        const BYTE *mac=row->PhysicalAddress;
        static const BYTE zero[6]={0};
        if ((mac[0]&1) || !memcmp(mac,zero,6)) continue;
        NetworkAdapter *adapter=g_new0(NetworkAdapter,1);
        adapter->name=g_utf16_to_utf8((const gunichar2 *)row->Alias,-1,NULL,NULL,NULL);
        if (!adapter->name || !*adapter->name) {
            g_free(adapter->name); adapter->name=g_strdup("Ethernet");
        }
        g_snprintf(adapter->mac,sizeof adapter->mac,"%02X:%02X:%02X:%02X:%02X:%02X",mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
        adapter->index=row->InterfaceIndex;
        adapter->connected=row->OperStatus==IfOperStatusUp;
        g_ptr_array_add(adapters,adapter);
    }
    FreeMibTable(table);
#elif defined(__APPLE__)
    CFArrayRef interfaces=SCNetworkInterfaceCopyAll();
    if (!interfaces) {
        g_set_error_literal(error,g_quark_from_static_string("network-identity"),1,
                            "macOS could not list Ethernet adapters.");
        g_ptr_array_unref(adapters); return NULL;
    }
    SCDynamicStoreRef store=SCDynamicStoreCreate(NULL,CFSTR("Ethernet Messenger"),NULL,NULL);
    for (CFIndex i=0;i<CFArrayGetCount(interfaces);i++) {
        SCNetworkInterfaceRef interface=(SCNetworkInterfaceRef)CFArrayGetValueAtIndex(interfaces,i);
        CFStringRef type=SCNetworkInterfaceGetInterfaceType(interface);
        if (!type || !CFEqual(type,kSCNetworkInterfaceTypeEthernet)) continue;
        char *address=cf_string(SCNetworkInterfaceGetHardwareAddressString(interface));
        char *bsd_name=cf_string(SCNetworkInterfaceGetBSDName(interface));
        guint8 mac[6];
        if (!relay_mac_parse(address,mac) || !bsd_name || !*bsd_name) {
            g_free(address); g_free(bsd_name); continue;
        }
        NetworkAdapter *adapter=g_new0(NetworkAdapter,1);
        char *display=cf_string(SCNetworkInterfaceGetLocalizedDisplayName(interface));
        adapter->name=g_strdup_printf("%s (%s)",display && *display ? display : "Ethernet",bsd_name);
        char *normalized=relay_mac_format(mac);
        g_strlcpy(adapter->mac,normalized,sizeof adapter->mac);
        adapter->index=if_nametoindex(bsd_name);
        if (store) {
            CFStringRef key=SCDynamicStoreKeyCreateNetworkInterfaceEntity(NULL,kSCDynamicStoreDomainState,
                SCNetworkInterfaceGetBSDName(interface),kSCEntNetLink);
            CFPropertyListRef state=key ? SCDynamicStoreCopyValue(store,key) : NULL;
            if (state && CFGetTypeID(state)==CFDictionaryGetTypeID()) {
                CFTypeRef active=CFDictionaryGetValue((CFDictionaryRef)state,kSCPropNetLinkActive);
                adapter->connected=active && CFEqual(active,kCFBooleanTrue);
            }
            if (state) CFRelease(state);
            if (key) CFRelease(key);
        }
        g_ptr_array_add(adapters,adapter);
        g_free(normalized); g_free(display); g_free(address); g_free(bsd_name);
    }
    if (store) CFRelease(store);
    CFRelease(interfaces);
#else
    g_set_error_literal(error,g_quark_from_static_string("network-identity"),1,
                        "Automatic Ethernet detection is available on Windows and macOS. Supply --mac on this platform.");
    g_ptr_array_unref(adapters); return NULL;
#endif
    return adapters;
}

char *network_computer_name(void)
{
    char *name=NULL;
#ifdef _WIN32
    WCHAR buffer[MAX_COMPUTERNAME_LENGTH+1]; DWORD size=G_N_ELEMENTS(buffer);
    if (GetComputerNameW(buffer,&size)) name=g_utf16_to_utf8((const gunichar2 *)buffer,size,NULL,NULL,NULL);
#elif defined(__APPLE__)
    CFStringRef computer=SCDynamicStoreCopyComputerName(NULL,NULL);
    name=cf_string(computer);
    if (computer) CFRelease(computer);
#endif
    if (!name || !*name) { g_free(name); name=g_utf8_make_valid(g_get_host_name(),-1); }
    /* The application protocol allows 63 bytes; preserve UTF-8 boundaries. */
    if (strlen(name)>63) {
        char *end=name+63;
        while ((*end & 0xc0)==0x80) end--;
        *end='\0';
    }
    return name;
}
