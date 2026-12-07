#ifndef GUI_H
#define GUI_H
#include <gtk/gtk.h>
typedef struct Gui Gui;
typedef struct { const char *mac; const char *name; } Device;
typedef gboolean (*GuiSendFunc)(const char *mac, const char *message, gpointer data, GError **error);
/* All functions must be called on the GTK main thread while the window lives. */
Gui *gui_new(GtkApplication *app, const char *name, const char *mac, GuiSendFunc send, gpointer data);
/* Desktop discovery active-device snapshot (including or excluding local MAC), max 3 entries.
 * Copies strings; absent peers become inactive, not deleted. NULL,0 clears live peers. */
gboolean gui_update_devices(Gui *g, const Device *devices, gsize count);
gboolean gui_receive(Gui *g, const char *source_mac, const char *message);
void gui_set_status(Gui *g, const char *status);
void gui_present(Gui *g);
void gui_set_backend_cleanup(Gui *g, GDestroyNotify cleanup);
/* Caller owns returned normalized MAC, or NULL on invalid input. */
char *gui_normalize_mac(const char *mac);
#endif
