/* Raw Ethernet send/receive using libpcap (or Npcap on Windows). See ether.h. */
#ifdef _WIN32
#include <winsock2.h>
#include <iphlpapi.h>
#endif
#include "ether.h"
#include <pcap.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Headers needed to look up an interface's MAC address (differs per OS). */
#if defined(__APPLE__) || defined(__FreeBSD__)
#  include <ifaddrs.h>
#  include <net/if_dl.h>
#  include <sys/socket.h>
#elif defined(__linux__)
#  include <ifaddrs.h>
#  include <linux/if_packet.h>
#  include <sys/socket.h>
#endif

/* Everything we need to remember about an open interface. */
struct EtherHandle {
    pcap_t *pcap;                   /* the libpcap connection */
    uint8_t mac[ETHER_ADDR_LEN_];   /* our MAC address (used as the source) */
    char err[ETHER_ERRBUF_SIZE];    /* last error message */
};

/* Convert "AA:BB:CC:DD:EE:FF" (or with dashes) into 6 bytes. */
int ether_parse_mac(const char *s, uint8_t out[ETHER_ADDR_LEN_])
{
    unsigned v[6];
    char tail;  /* catches extra characters after the address */
    /* Try the colon form, then the dash form. Must match exactly 6 numbers. */
    if (!s || (sscanf(s, "%2x:%2x:%2x:%2x:%2x:%2x%c", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &tail) != 6
            && sscanf(s, "%2x-%2x-%2x-%2x-%2x-%2x%c", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &tail) != 6))
        return -1;
    for (int i = 0; i < 6; i++) out[i] = (uint8_t)v[i];
    return 0;
}

/* Convert 6 bytes into "AA:BB:CC:DD:EE:FF". */
void ether_format_mac(const uint8_t m[ETHER_ADDR_LEN_], char out[18])
{
    snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

/* Find the MAC address of an interface by name. Returns 0 if found.
 * libpcap can't do this, so we ask the operating system directly. */
static int lookup_mac(const char *ifname, uint8_t out[ETHER_ADDR_LEN_])
{
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__linux__)
    struct ifaddrs *list, *it;
    int found = -1;
    if (getifaddrs(&list) != 0) return -1;  /* get all addresses of all interfaces */
    for (it = list; it; it = it->ifa_next) {
        /* skip entries for other interfaces */
        if (!it->ifa_addr || strcmp(it->ifa_name, ifname) != 0) continue;
#  if defined(__linux__)
        /* Linux: the MAC is in an AF_PACKET entry */
        if (it->ifa_addr->sa_family == AF_PACKET) {
            const struct sockaddr_ll *ll = (const struct sockaddr_ll *)it->ifa_addr;
            if (ll->sll_halen == 6) { memcpy(out, ll->sll_addr, 6); found = 0; break; }
        }
#  else
        /* macOS: the MAC is in an AF_LINK entry */
        if (it->ifa_addr->sa_family == AF_LINK) {
            const struct sockaddr_dl *dl = (const struct sockaddr_dl *)it->ifa_addr;
            if (dl->sdl_alen == 6) { memcpy(out, LLADDR(dl), 6); found = 0; break; }
        }
#  endif
    }
    freeifaddrs(list);
    return found;
#elif defined(_WIN32)
    ULONG size=0;
    if (GetAdaptersAddresses(AF_UNSPEC,0,NULL,NULL,&size)!=ERROR_BUFFER_OVERFLOW) return -1;
    IP_ADAPTER_ADDRESSES *list=malloc(size);
    if (!list) return -1;
    int found=-1;
    if (GetAdaptersAddresses(AF_UNSPEC,0,NULL,list,&size)==NO_ERROR)
        for (IP_ADAPTER_ADDRESSES *a=list;a;a=a->Next)
            if (a->PhysicalAddressLength==6 && strstr(ifname,a->AdapterName)) {
                memcpy(out,a->PhysicalAddress,6); found=0; break;
            }
    free(list); return found;
#else
    /* Unsupported platform. */
    (void)ifname; (void)out;
    return -1;
#endif
}

/* Print every interface pcap can use, with its MAC address. */
int ether_list_interfaces(char errbuf[ETHER_ERRBUF_SIZE])
{
    pcap_if_t *devs;
    char pe[PCAP_ERRBUF_SIZE];
    if (pcap_findalldevs(&devs, pe) != 0) { snprintf(errbuf, ETHER_ERRBUF_SIZE, "%s", pe); return -1; }
    for (pcap_if_t *d = devs; d; d = d->next) {
        uint8_t mac[6];
        char ms[18] = "-";  /* shows "-" if the interface has no MAC */
        if (lookup_mac(d->name, mac) == 0) ether_format_mac(mac, ms);
        printf("%-12s %-17s %s\n", d->name, ms, d->description ? d->description : "");
    }
    pcap_freealldevs(devs);
    return 0;
}

/* Resolve the GUI's station address to an actual pcap device name. */
EtherHandle *ether_open_mac(const uint8_t mac[6], char errbuf[ETHER_ERRBUF_SIZE])
{
    pcap_if_t *devs=NULL;
    char pe[PCAP_ERRBUF_SIZE];
    if (pcap_findalldevs(&devs,pe)!=0) {
        snprintf(errbuf,ETHER_ERRBUF_SIZE,"%s",pe); return NULL;
    }
    EtherHandle *h=NULL;
    snprintf(errbuf,ETHER_ERRBUF_SIZE,"No capture interface matches the selected MAC address.");
    for (pcap_if_t *d=devs;d;d=d->next) {
        uint8_t candidate[6];
        if (lookup_mac(d->name,candidate)==0 && !memcmp(mac,candidate,6)) {
            h=ether_open(d->name,mac,errbuf); break;
        }
    }
    pcap_freealldevs(devs); return h;
}

int ether_nonblock(EtherHandle *h)
{
    char pe[PCAP_ERRBUF_SIZE];
    if (pcap_setnonblock(h->pcap,1,pe)==0) return 0;
    snprintf(h->err,sizeof h->err,"%s",pe); return -1;
}

/* Open an interface for sending and receiving our packets. */
EtherHandle *ether_open(const char *ifname, const uint8_t *src_mac, char errbuf[ETHER_ERRBUF_SIZE])
{
    char pe[PCAP_ERRBUF_SIZE] = "";
    EtherHandle *h = calloc(1, sizeof *h);
    if (!h) { snprintf(errbuf, ETHER_ERRBUF_SIZE, "out of memory"); return NULL; }

    /* Create the pcap connection and set its options. */
    h->pcap = pcap_create(ifname, pe);
    if (!h->pcap) { snprintf(errbuf, ETHER_ERRBUF_SIZE, "%s", pe); free(h); return NULL; }
    pcap_set_snaplen(h->pcap, 65535);      /* capture the whole packet */
    pcap_set_promisc(h->pcap, 1);          /* also see packets meant for other MACs */
    pcap_set_timeout(h->pcap, 100);        /* ether_recv() waits at most 100 ms */
    pcap_set_immediate_mode(h->pcap, 1);   /* hand us packets right away, no batching */

    /* Actually open the interface. */
    int rc = pcap_activate(h->pcap);
    if (rc < 0) {
        snprintf(errbuf, ETHER_ERRBUF_SIZE, "%s: %s", ifname, pcap_geterr(h->pcap));
        pcap_close(h->pcap); free(h); return NULL;
    }

    /* Make sure it's an Ethernet interface (not loopback, VPN, etc). */
    if (pcap_datalink(h->pcap) != DLT_EN10MB) {
        snprintf(errbuf, ETHER_ERRBUF_SIZE, "%s is not an Ethernet interface (link type %s)",
                 ifname, pcap_datalink_val_to_name(pcap_datalink(h->pcap)));
        pcap_close(h->pcap); free(h); return NULL;
    }

    /* Use the MAC we were given, or look it up. */
    if (src_mac) memcpy(h->mac, src_mac, 6);
    else if (lookup_mac(ifname, h->mac) != 0) {
        snprintf(errbuf, ETHER_ERRBUF_SIZE, "could not determine MAC of %s; pass it explicitly", ifname);
        pcap_close(h->pcap); free(h); return NULL;
    }

    /* Filter: only give us packets with our type (0x88B5), ignore everything else. */
    struct bpf_program prog;
    char filter[64];
    snprintf(filter, sizeof filter, "ether proto 0x%04x", ETHER_TYPE);
    if (pcap_compile(h->pcap, &prog, filter, 1, PCAP_NETMASK_UNKNOWN) != 0) {
        snprintf(errbuf, ETHER_ERRBUF_SIZE, "filter: %s", pcap_geterr(h->pcap));
        pcap_close(h->pcap); free(h); return NULL;
    }
    if (pcap_setfilter(h->pcap,&prog)!=0) {
        snprintf(errbuf,ETHER_ERRBUF_SIZE,"filter: %s",pcap_geterr(h->pcap));
        pcap_freecode(&prog); pcap_close(h->pcap); free(h); return NULL;
    }
    pcap_freecode(&prog);
    return h;
}

/* Close the interface and free memory. */
void ether_close(EtherHandle *h)
{
    if (!h) return;
    pcap_close(h->pcap);
    free(h);
}

const uint8_t *ether_local_mac(const EtherHandle *h) { return h->mac; }
const char *ether_error(EtherHandle *h) { return h->err; }

/* Build a packet around the message and send it. */
int ether_send(EtherHandle *h, const uint8_t dst[ETHER_ADDR_LEN_], const void *payload, size_t len)
{
    uint8_t frame[ETHER_MAX_FRAME];

    /* Message must fit in one packet. */
    if (len > ETHER_MAX_PAYLOAD) {
        snprintf(h->err, sizeof h->err, "payload too large (%zu > %d)", len, ETHER_MAX_PAYLOAD);
        return -1;
    }

    memcpy(frame, dst, 6);                  /* bytes 0-5:   destination MAC */
    memcpy(frame + 6, h->mac, 6);           /* bytes 6-11:  source MAC (us) */
    frame[12] = (ETHER_TYPE >> 8) & 0xFF;   /* bytes 12-13: packet type */
    frame[13] = ETHER_TYPE & 0xFF;
    frame[14] = (len >> 8) & 0xFF;          /* bytes 14-15: message length */
    frame[15] = len & 0xFF;
    memcpy(frame + 16, payload, len);       /* bytes 16+:   the message */

    /* Ethernet packets must be at least 60 bytes, so pad short ones with zeros. */
    size_t total = ETHER_HDR_LEN_ + 2 + len;
    if (total < ETHER_MIN_FRAME) { memset(frame + total, 0, ETHER_MIN_FRAME - total); total = ETHER_MIN_FRAME; }

    /* Send it. */
    if (pcap_sendpacket(h->pcap, frame, (int)total) != 0) {
        snprintf(h->err, sizeof h->err, "send: %s", pcap_geterr(h->pcap));
        return -1;
    }
    return 0;
}

/* Wait for one packet and pull the message out of it. */
int ether_recv(EtherHandle *h, uint8_t src[ETHER_ADDR_LEN_], uint8_t dst[ETHER_ADDR_LEN_], void *buf, size_t cap)
{
    struct pcap_pkthdr *hdr;
    const u_char *data;

    /* Get the next packet (1 = got one, 0 = timed out, negative = error). */
    int rc = pcap_next_ex(h->pcap, &hdr, &data);
    if (rc == 0) return -2;
    if (rc < 0) { snprintf(h->err, sizeof h->err, "recv: %s", pcap_geterr(h->pcap)); return -1; }

    /* Too short to even have a header and length, ignore it. */
    if (hdr->caplen < ETHER_HDR_LEN_ + 2 || hdr->caplen != hdr->len ||
        data[12] != 0x88 || data[13] != 0xb5) return -2;

    /* Read the message length, but never copy more than we actually have. */
    size_t len = ((size_t)data[14] << 8) | data[15];
    size_t avail = hdr->caplen - ETHER_HDR_LEN_ - 2;
    if (len > avail || len > cap || len > ETHER_MAX_PAYLOAD) return -2;

    /* Copy out the MACs and the message. */
    if (dst) memcpy(dst, data, 6);
    if (src) memcpy(src, data + 6, 6);
    memcpy(buf, data + 16, len);
    return (int)len;
}
