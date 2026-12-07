#ifndef PROTOCOL_H
#define PROTOCOL_H
#include <glib.h>
/* Desktop-to-desktop payload; the board forwards Ethernet transparently. */
#define RELAY_MAX_TEXT 1400
enum { RELAY_HELLO=1, RELAY_TEXT=3, RELAY_BYE=5 };
gboolean relay_mac_parse(const char *text, guint8 mac[6]);
char *relay_mac_format(const guint8 mac[6]);
GBytes *relay_message(guint8 type,const char *text);
gboolean relay_decode(const guint8 *payload,gsize length,guint8 *type,char **text);
#endif
