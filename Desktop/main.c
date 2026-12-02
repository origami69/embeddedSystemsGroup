#include "gui.h"
#include <stdio.h>
#include <string.h>
static gboolean demo=FALSE;
static const char *local_mac=NULL;
static void activate(GtkApplication *app,gpointer data)
{
    (void)data;
    GtkWindow *window=gtk_application_get_active_window(app);
    if (window) { gtk_window_present(window); return; }
    /* Pass actual backend callback instead of NULL when ready. */
    Gui *gui=gui_new(app,demo ? "Computer 1" : g_get_host_name(),local_mac,demo,NULL,NULL);
    if (gui) gui_present(gui);
}
int main(int argc,char **argv)
{
    if (argc==2 && !strcmp(argv[1],"--test")) { demo=TRUE; local_mac="02:00:00:00:00:01"; }
    else if (argc==3 && !strcmp(argv[1],"--mac")) local_mac=argv[2];
    else { fprintf(stderr,"Usage: %s --test | --mac XX:XX:XX:XX:XX:XX\n",argv[0]); return 1; }
    char *valid=gui_normalize_mac(local_mac);
    if (!valid) { fprintf(stderr,"Invalid station MAC address\n"); return 1; } g_free(valid);
    GtkApplication *app=gtk_application_new("com.embedded.messenger",G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app,"activate",G_CALLBACK(activate),NULL);
    int status=g_application_run(G_APPLICATION(app),1,argv); g_object_unref(app); return status;
}
