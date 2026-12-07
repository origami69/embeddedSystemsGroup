#ifndef NETWORK_IDENTITY_H
#define NETWORK_IDENTITY_H
#include <glib.h>

typedef struct {
    char *name;
    char mac[18];
    guint32 index;
    gboolean connected;
} NetworkAdapter;

/* Owned array of physical wired adapters, including disconnected adapters.
 * Names and addresses are local machine information; no network requests. */
GPtrArray *network_adapters(GError **error);
char *network_computer_name(void);
#endif
