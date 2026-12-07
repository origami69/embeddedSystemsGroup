#ifndef PROTOCOL_H
#define PROTOCOL_H
#include <glib.h>
/* Application frame format shared with the firmware switching core. */
#define RELAY_HEADER 21
#define RELAY_MAX_FRAME 1514
#define RELAY_MAX_TEXT 1400
enum { RELAY_HELLO=1, RELAY_PEERS=2, RELAY_TEXT=3, RELAY_ERROR=4 };
gboolean relay_mac_parse(const char *text, guint8 mac[6]);
char *relay_mac_format(const guint8 mac[6]);
GBytes *relay_frame(guint8 type, const guint8 dst[6], const guint8 src[6], const void *payload, gsize length);
gboolean relay_decode(const guint8 *frame, gsize length, guint8 *type, const guint8 **payload, gsize *size);
#endif
