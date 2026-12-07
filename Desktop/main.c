#include "gui.h"
#include "backend.h"
#include "network_identity.h"
#include "runtime.h"
#include <stdio.h>
#include <string.h>

typedef struct {
    GtkApplication *app;
    GtkWidget *chooser, *dropdown;
    const char *mac, *name, *interface;
    char *computer_name;
    GPtrArray *adapters;
} Startup;

static void activate(GtkApplication *app,gpointer data);

static void open_messenger(Startup *startup,const char *mac)
{
    Gui *gui=backend_open(startup->app,startup->name ? startup->name : startup->computer_name,mac,startup->interface);
    if (gui) gui_present(gui);
}

static void select_adapter(GtkButton *button,gpointer data)
{
    (void)button;
    Startup *startup=data;
    guint selected=gtk_drop_down_get_selected(GTK_DROP_DOWN(startup->dropdown));
    if (!startup->adapters || selected>=startup->adapters->len) return;
    NetworkAdapter *adapter=g_ptr_array_index(startup->adapters,selected);
    open_messenger(startup,adapter->mac);
    gtk_window_destroy(GTK_WINDOW(startup->chooser));
    startup->chooser=NULL; startup->dropdown=NULL;
}

static void refresh_adapters(GtkButton *button,gpointer data)
{
    (void)button;
    Startup *startup=data;
    /* Keep the application alive while replacing its only window. */
    g_application_hold(G_APPLICATION(startup->app));
    gtk_window_destroy(GTK_WINDOW(startup->chooser));
    startup->chooser=NULL; startup->dropdown=NULL;
    activate(startup->app,startup);
    g_application_release(G_APPLICATION(startup->app));
}

static void choose_adapter(Startup *startup,const char *problem)
{
    startup->chooser=gtk_application_window_new(startup->app);
    gtk_window_set_title(GTK_WINDOW(startup->chooser),"Ethernet Messenger - Network Adapter");
    gtk_window_set_default_size(GTK_WINDOW(startup->chooser),560,220);
    GtkWidget *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,14);
    gtk_widget_set_margin_start(box,24); gtk_widget_set_margin_end(box,24);
    gtk_widget_set_margin_top(box,24); gtk_widget_set_margin_bottom(box,24);
    gtk_window_set_child(GTK_WINDOW(startup->chooser),box);
    GtkWidget *message=gtk_label_new(problem ? problem : "Choose the wired Ethernet adapter connected to the board.");
    gtk_label_set_wrap(GTK_LABEL(message),TRUE);
    gtk_label_set_xalign(GTK_LABEL(message),0);
    gtk_box_append(GTK_BOX(box),message);
    if (startup->adapters && startup->adapters->len) {
        char **labels=g_new0(char *,startup->adapters->len+1);
        for (guint i=0;i<startup->adapters->len;i++) {
            NetworkAdapter *adapter=g_ptr_array_index(startup->adapters,i);
            labels[i]=g_strdup_printf("%s | %s | %s",adapter->name,adapter->mac,
                                      adapter->connected ? "Connected" : "Disconnected");
        }
        startup->dropdown=gtk_drop_down_new_from_strings((const char * const *)labels);
        g_strfreev(labels);
        gtk_box_append(GTK_BOX(box),startup->dropdown);
        GtkWidget *use=gtk_button_new_with_label("Use this adapter");
        gtk_widget_add_css_class(use,"suggested-action");
        g_signal_connect(use,"clicked",G_CALLBACK(select_adapter),startup);
        gtk_box_append(GTK_BOX(box),use);
    }
    GtkWidget *refresh=gtk_button_new_with_label("Refresh adapters");
    g_signal_connect(refresh,"clicked",G_CALLBACK(refresh_adapters),startup);
    gtk_box_append(GTK_BOX(box),refresh);
    gtk_window_present(GTK_WINDOW(startup->chooser));
}

static void activate(GtkApplication *app,gpointer data)
{
    Startup *startup=data;
    GtkWindow *window=gtk_application_get_active_window(app);
    if (window) { gtk_window_present(window); return; }
    if (startup->mac || startup->interface) { open_messenger(startup,startup->mac); return; }
    g_clear_pointer(&startup->adapters,g_ptr_array_unref);
    GError *error=NULL;
    startup->adapters=network_adapters(&error);
    if (!startup->adapters) {
        choose_adapter(startup,error ? error->message : "Could not read Ethernet adapters.");
        g_clear_error(&error); return;
    }
    if (!startup->adapters->len) {
        choose_adapter(startup,"No wired Ethernet adapter was found. Connect an Ethernet adapter, then refresh.");
        return;
    }
    guint connected=0, selected=0;
    for (guint i=0;i<startup->adapters->len;i++) {
        NetworkAdapter *adapter=g_ptr_array_index(startup->adapters,i);
        if (adapter->connected) { connected++; selected=i; }
    }
    if (startup->adapters->len==1 || connected==1) {
        NetworkAdapter *adapter=g_ptr_array_index(startup->adapters,connected==1 ? selected : 0);
        open_messenger(startup,adapter->mac);
    } else choose_adapter(startup,NULL);
}

int main(int argc,char **argv)
{
    runtime_initialize();
    Startup startup={0};
    gboolean list=FALSE;
    for (int i=1;i<argc;i++) {
        if (!strcmp(argv[i],"--mac") && i+1<argc) startup.mac=argv[++i];
        else if (!strcmp(argv[i],"--interface") && i+1<argc) startup.interface=argv[++i];
        else if (!strcmp(argv[i],"--name") && i+1<argc) startup.name=argv[++i];
        else if (!strcmp(argv[i],"--list-adapters")) list=TRUE;
        else if (!strcmp(argv[i],"--help")) {
            printf("Usage: %s [--interface PCAP_DEVICE] [--mac XX:XX:XX:XX:XX:XX] [--name NAME] [--list-adapters]\n",argv[0]);
            return 0;
        } else goto usage;
    }
    if (startup.name && (!*startup.name || strlen(startup.name)>63 || !g_utf8_validate(startup.name,-1,NULL))) goto usage;
    if (startup.mac) {
        char *valid=gui_normalize_mac(startup.mac);
        if (!valid) { fprintf(stderr,"Invalid station MAC address\n"); return 1; }
        g_free(valid);
    }
    startup.computer_name=network_computer_name();
    if (list) {
        GError *error=NULL;
        startup.adapters=network_adapters(&error);
        printf("Computer: %s\n",startup.computer_name);
        if (!startup.adapters) {
            fprintf(stderr,"%s\n",error->message); g_clear_error(&error);
            g_free(startup.computer_name); return 1;
        }
        if (!startup.adapters->len) printf("No wired Ethernet adapters found.\n");
        for (guint i=0;i<startup.adapters->len;i++) {
            NetworkAdapter *adapter=g_ptr_array_index(startup.adapters,i);
            printf("%s | %s | %s\n",adapter->name,adapter->mac,adapter->connected ? "Connected" : "Disconnected");
        }
        g_ptr_array_unref(startup.adapters); g_free(startup.computer_name); return 0;
    }
    startup.app=gtk_application_new("com.embedded.messenger",G_APPLICATION_NON_UNIQUE);
    g_signal_connect(startup.app,"activate",G_CALLBACK(activate),&startup);
    int status=g_application_run(G_APPLICATION(startup.app),1,argv);
    g_object_unref(startup.app);
    g_clear_pointer(&startup.adapters,g_ptr_array_unref);
    g_free(startup.computer_name);
    return status;
usage:
    fprintf(stderr,"Usage: %s [--interface PCAP_DEVICE] [--mac XX:XX:XX:XX:XX:XX] [--name NAME] [--list-adapters]\n",argv[0]);
    return 1;
}
