#ifndef ETHER_H
#define ETHER_H
/*
 * Simple API for sending and receiving raw Ethernet packets.
 * Uses libpcap on macOS/Linux and Npcap on Windows (same functions).
 *
 * What a packet looks like:
 *   [destination MAC 6 bytes][source MAC 6 bytes][type 2 bytes][length 2 bytes][message][padding]
 *
 * The 2-byte length tells the receiver how long the message is, so it can
 * ignore the zero padding Ethernet adds to short packets.
 */
#include <stddef.h>
#include <stdint.h>

#define ETHER_ADDR_LEN_   6        /* a MAC address is 6 bytes */
#define ETHER_TYPE        0x88B5   /* our packet type (reserved for experiments) */
#define ETHER_HDR_LEN_    14       /* dest MAC + source MAC + type */
#define ETHER_MIN_FRAME   60       /* smallest packet allowed (shorter ones get padded) */
#define ETHER_MAX_FRAME   1514     /* biggest packet allowed */
#define ETHER_MAX_PAYLOAD (ETHER_MAX_FRAME - ETHER_HDR_LEN_ - 2)  /* biggest message: 1498 bytes */
#define ETHER_ERRBUF_SIZE 512      /* size of buffers that hold error messages */

/* An open network interface. Get one from ether_open(), free it with ether_close(). */
typedef struct EtherHandle EtherHandle;

/* Print every network interface and its MAC address. Returns 0 if it worked. */
int ether_list_interfaces(char errbuf[ETHER_ERRBUF_SIZE]);

/* Open a network interface (like "en0") for sending and receiving.
 * src_mac: your MAC address, or NULL to look it up automatically
 *          (automatic lookup works on macOS/Linux/Windows).
 * Returns NULL on failure and puts the reason in errbuf. */
EtherHandle *ether_open(const char *ifname, const uint8_t *src_mac, char errbuf[ETHER_ERRBUF_SIZE]);

EtherHandle *ether_open_mac(const uint8_t mac[6], char errbuf[ETHER_ERRBUF_SIZE]);
/* Make receive polling return immediately when no packet is available. */
int ether_nonblock(EtherHandle *h);

/* Close the interface and free memory. */
void ether_close(EtherHandle *h);

/* Get the MAC address this handle sends from. */
const uint8_t *ether_local_mac(const EtherHandle *h);

/* Send a message to the MAC address dst.
 * Returns 0 if it worked, -1 if it failed (call ether_error() to see why). */
int ether_send(EtherHandle *h, const uint8_t dst[ETHER_ADDR_LEN_], const void *payload, size_t len);

/* Read one packet (immediate when ether_nonblock has been enabled).
 * Copies the message into buf and the sender/receiver MACs into src/dst.
 * Returns:  message length (0 or more) if a packet arrived
 *           -2 if nothing arrived in time (just call it again)
 *           -1 on error (call ether_error() to see why) */
int ether_recv(EtherHandle *h, uint8_t src[ETHER_ADDR_LEN_], uint8_t dst[ETHER_ADDR_LEN_], void *buf, size_t cap);

/* Get the last error message for this handle. */
const char *ether_error(EtherHandle *h);

/* Turn "AA:BB:CC:DD:EE:FF" into 6 bytes. Returns 0 if it worked. */
int ether_parse_mac(const char *s, uint8_t out[ETHER_ADDR_LEN_]);

/* Turn 6 bytes into "AA:BB:CC:DD:EE:FF". out must hold 18 chars. */
void ether_format_mac(const uint8_t mac[ETHER_ADDR_LEN_], char out[18]);

#endif
