#include "gui.h"
#include <string.h>

typedef struct {
    char *mac, *name;
    gboolean active;
    guint unread;
    GtkTextBuffer *history;
    GtkWidget *row, *title, *state;
} Peer;

struct Gui {
    GtkWidget *window, *sidebar, *chat, *heading, *detail, *entry, *send_button, *status, *empty, *stack, *demo_receive;
    GHashTable *peers;
    Peer *selected;
    char *local_mac;
    gboolean demo;
    GuiSendFunc send;
    gpointer data;
};

char *gui_normalize_mac(const char *mac)
{
    if (!mac || strlen(mac) != 17) return NULL;
    for (int i = 0; i < 17; i++)
        if ((i % 3 == 2) ? mac[i] != ':' : !g_ascii_isxdigit(mac[i])) return NULL;
    /* Only individual, nonzero station addresses. */
    if ((g_ascii_xdigit_value(mac[1]) & 1) || !strcmp(mac, "00:00:00:00:00:00")) return NULL;
    return g_ascii_strup(mac, -1);
}

static GtkWidget *label(const char *text)
{
    GtkWidget *w = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(w), 0);
    gtk_label_set_wrap(GTK_LABEL(w), TRUE);
    return w;
}
static void margins(GtkWidget *w, int n)
{
    gtk_widget_set_margin_start(w,n); gtk_widget_set_margin_end(w,n);
    gtk_widget_set_margin_top(w,n); gtk_widget_set_margin_bottom(w,n);
}
static void peer_free(gpointer data)
{
    Peer *p = data;
    g_free(p->mac); g_free(p->name); g_object_unref(p->history); g_free(p);
}
static void gui_free(gpointer data)
{
    Gui *g = data;
    g_hash_table_unref(g->peers); g_free(g->local_mac); g_free(g);
}
void gui_set_status(Gui *g, const char *status)
{ gtk_label_set_text(GTK_LABEL(g->status), status); }
static void update_row(Peer *p)
{
    char *s = p->unread ? g_strdup_printf("%s (%u)",p->name,p->unread) : g_strdup(p->name);
    gtk_label_set_text(GTK_LABEL(p->title),s); g_free(s);
    gtk_label_set_text(GTK_LABEL(p->state),p->active ? "● Active" : "○ Inactive");
    gtk_widget_remove_css_class(p->state,p->active ? "offline" : "online");
    gtk_widget_add_css_class(p->state,p->active ? "online" : "offline");
}
static void scroll_bottom(Gui *g)
{
    if (!g->selected) return;
    GtkTextBuffer *b = g->selected->history;
    GtkTextIter end; gtk_text_buffer_get_end_iter(b,&end);
    GtkTextMark *mark = gtk_text_buffer_get_mark(b,"bottom");
    if (mark) gtk_text_buffer_move_mark(b,mark,&end);
    else mark = gtk_text_buffer_create_mark(b,"bottom",&end,FALSE);
    gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(g->chat),mark);
}
static void refresh(Gui *g)
{
    Peer *p = g->selected;
    gboolean active = p && p->active;
    gboolean writable = active && (g->demo || g->send);
    gtk_label_set_text(GTK_LABEL(g->heading),p ? p->name : "Select a conversation");
    char *s = p ? g_strdup_printf("%s  •  %s",p->mac,active ? "Connected" : "Disconnected") : g_strdup("Waiting for devices from the relay");
    gtk_label_set_text(GTK_LABEL(g->detail),s); g_free(s);
    gtk_widget_set_sensitive(g->entry,writable);
    gtk_widget_set_sensitive(g->send_button,writable && *gtk_editable_get_text(GTK_EDITABLE(g->entry)));
    if (g->demo_receive) gtk_widget_set_sensitive(g->demo_receive,active);
    gtk_entry_set_placeholder_text(GTK_ENTRY(g->entry),!p ? "Select a device" : !active ? "Device offline" : !writable ? "Backend not connected" : "Type a message...");
    gtk_stack_set_visible_child_name(GTK_STACK(g->stack),p && gtk_text_buffer_get_char_count(p->history) ? "chat" : "empty");
    gtk_label_set_text(GTK_LABEL(g->empty),p ? "No messages yet." : "No conversation selected.");
}
static void selection_changed(GtkListBox *box, GtkListBoxRow *row, gpointer data)
{
    (void)box; Gui *g = data;
    g->selected = row ? g_object_get_data(G_OBJECT(row),"peer") : NULL;
    gtk_editable_set_text(GTK_EDITABLE(g->entry),"");
    if (g->selected) {
        g->selected->unread = 0; update_row(g->selected);
        gtk_text_view_set_buffer(GTK_TEXT_VIEW(g->chat),g->selected->history);
    }
    refresh(g); scroll_bottom(g);
}
static Peer *ensure_peer(Gui *g, const char *mac, const char *name)
{
    Peer *p = g_hash_table_lookup(g->peers,mac);
    if (p) {
        if (name && *name) { g_free(p->name); p->name = g_utf8_make_valid(name,-1); }
        return p;
    }
    p = g_new0(Peer,1); p->mac = g_strdup(mac); p->name = g_utf8_make_valid(name && *name ? name : mac,-1);
    p->history = gtk_text_buffer_new(NULL);
    gtk_text_buffer_create_tag(p->history,"header","weight",PANGO_WEIGHT_BOLD,NULL);
    p->row = gtk_list_box_row_new();
    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL,5); margins(card,12);
    p->title = label(p->name); gtk_widget_add_css_class(p->title,"heading");
    gtk_box_append(GTK_BOX(card),p->title);
    GtkWidget *address = label(mac); gtk_widget_add_css_class(address,"dim-label");
    gtk_box_append(GTK_BOX(card),address);
    p->state = label("○ Inactive"); gtk_widget_add_css_class(p->state,"offline");
    gtk_box_append(GTK_BOX(card),p->state);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(p->row),card);
    g_object_set_data(G_OBJECT(p->row),"peer",p);
    g_hash_table_insert(g->peers,g_strdup(mac),p);
    gtk_list_box_append(GTK_LIST_BOX(g->sidebar),p->row);
    return p;
}

gboolean gui_update_devices(Gui *g, const Device *devices, gsize count)
{
    if (count > 3 || (count && !devices)) return FALSE;
    char *macs[3] = {NULL}; gboolean ok = TRUE; guint remote = 0;
    for (gsize i=0;i<count;i++) {
        macs[i] = gui_normalize_mac(devices[i].mac);
        if (!macs[i]) { ok=FALSE; break; }
        for (gsize j=0;j<i;j++) if (!strcmp(macs[i],macs[j])) ok=FALSE;
        if (strcmp(macs[i],g->local_mac)) remote++;
    }
    if (remote > 2) ok=FALSE;
    if (ok) {
        GHashTableIter iter; gpointer value;
        g_hash_table_iter_init(&iter,g->peers);
        while (g_hash_table_iter_next(&iter,NULL,&value)) ((Peer*)value)->active=FALSE;
        Peer *first=NULL;
        for (gsize i=0;i<count;i++) {
            if (!strcmp(macs[i],g->local_mac)) continue;
            Peer *p=ensure_peer(g,macs[i],devices[i].name); p->active=TRUE; if (!first) first=p;
        }
        g_hash_table_iter_init(&iter,g->peers);
        while (g_hash_table_iter_next(&iter,NULL,&value)) update_row(value);
        if (!g->selected && first) gtk_list_box_select_row(GTK_LIST_BOX(g->sidebar),GTK_LIST_BOX_ROW(first->row));
        refresh(g);
        char *s=g_strdup_printf("%s | %u active peers | %u known peers",g->demo ? "Test mode — no Ethernet traffic" : "Device snapshot received",remote,g_hash_table_size(g->peers));
        gui_set_status(g,s); g_free(s);
    }
    for (gsize i=0;i<count;i++) g_free(macs[i]);
    return ok;
}
static void append_message(Gui *g, Peer *p, const char *author, const char *message)
{
    GDateTime *now=g_date_time_new_now_local(); char *time=g_date_time_format(now,"%H:%M:%S");
    char *header=g_strdup_printf("%s  ·  %s\n",author,time);
    char *valid=g_utf8_make_valid(message,-1); GtkTextIter end;
    gtk_text_buffer_get_end_iter(p->history,&end);
    gtk_text_buffer_insert_with_tags_by_name(p->history,&end,header,-1,"header",NULL);
    gtk_text_buffer_insert(p->history,&end,valid,-1); gtk_text_buffer_insert(p->history,&end,"\n\n",-1);
    g_free(valid); g_free(header); g_free(time); g_date_time_unref(now);
    if (p==g->selected) { refresh(g); scroll_bottom(g); }
    else { p->unread++; update_row(p); }
}
gboolean gui_receive(Gui *g,const char *source_mac,const char *message)
{
    char *mac=gui_normalize_mac(source_mac);
    if (!mac || !message || !strcmp(mac,g->local_mac)) { g_free(mac); return FALSE; }
    Peer *p=g_hash_table_lookup(g->peers,mac); g_free(mac);
    if (!p) return FALSE; /* Wait for authoritative registration snapshot. */
    append_message(g,p,p->name,message); return TRUE;
}
static void send_message(Gui *g)
{
    Peer *p=g->selected;
    char *message=g_strdup(gtk_editable_get_text(GTK_EDITABLE(g->entry)));
    if (!p || !p->active || !*g_strstrip(message) || (!g->demo && !g->send)) { g_free(message); return; }
    if (!g->demo) {
        GError *error=NULL;
        if (!g->send(p->mac,message,g->data,&error)) { gui_set_status(g,error ? error->message : "Transmission failed"); g_clear_error(&error); g_free(message); return; }
    }
    append_message(g,p,g->demo ? "You (test)" : "You",message);
    gtk_editable_set_text(GTK_EDITABLE(g->entry),"");
    gui_set_status(g,g->demo ? "Test message logged locally" : "Message submitted to backend"); g_free(message);
}
static void send_clicked(GtkButton *b,gpointer data) { (void)b; send_message(data); }
static void entry_activate(GtkEntry *e,gpointer data) { (void)e; send_message(data); }
static void entry_changed(GtkEditable *e,gpointer data) { (void)e; refresh(data); }
static void receive_clicked(GtkButton *b,gpointer data) { (void)b; Gui *g=data; if (g->selected && g->selected->active) gui_receive(g,g->selected->mac,"Hello from a simulated peer!"); }

/* Demo controls feed exactly the same snapshot API as the future backend. */
static const Device test_devices[] = {
    {"02:00:00:00:00:02","Computer 2"}, {"02:00:00:00:00:03","Computer 3"},
    {"02:00:00:00:00:04","Computer 4"}, {"02:00:00:00:00:05","Computer 5"}
};
typedef struct { Gui *g; GtkWidget *checks[G_N_ELEMENTS(test_devices)]; gboolean updating; } Demo;
static void demo_changed(GtkCheckButton *button,gpointer data)
{
    Demo *d=data; if (d->updating) return;
    Device active[2]; guint n=0;
    for (guint i=0;i<G_N_ELEMENTS(test_devices);i++) if (gtk_check_button_get_active(GTK_CHECK_BUTTON(d->checks[i]))) {
        if (n==2) { d->updating=TRUE; gtk_check_button_set_active(button,FALSE); d->updating=FALSE; gui_set_status(d->g,"Only two remote peers can be connected at once."); return; }
        active[n++]=test_devices[i];
    }
    gui_update_devices(d->g,active,n);
}
static GtkWidget *demo_panel(Gui *g)
{
    Demo *d=g_new0(Demo,1); d->g=g;
    GtkWidget *panel=gtk_box_new(GTK_ORIENTATION_VERTICAL,5);
    g_object_set_data_full(G_OBJECT(panel),"demo",d,g_free);
    gtk_box_append(GTK_BOX(panel),label("Test connections (maximum two remote peers)"));
    GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8); gtk_box_append(GTK_BOX(panel),row);
    for (guint i=0;i<G_N_ELEMENTS(test_devices);i++) {
        d->checks[i]=gtk_check_button_new_with_label(test_devices[i].name);
        gtk_check_button_set_active(GTK_CHECK_BUTTON(d->checks[i]),i<2);
        gtk_box_append(GTK_BOX(row),d->checks[i]);
    }
    for (guint i=0;i<G_N_ELEMENTS(test_devices);i++) g_signal_connect(d->checks[i],"toggled",G_CALLBACK(demo_changed),d);
    g->demo_receive=gtk_button_new_with_label("Simulate incoming message");
    g_signal_connect(g->demo_receive,"clicked",G_CALLBACK(receive_clicked),g);
    gtk_box_append(GTK_BOX(panel),g->demo_receive);
    return panel;
}
Gui *gui_new(GtkApplication *app,const char *name,const char *mac,gboolean demo,GuiSendFunc send,gpointer data)
{
    char *normalized=gui_normalize_mac(mac); if (!normalized) return NULL;
    Gui *g=g_new0(Gui,1); g->local_mac=normalized; g->demo=demo; g->send=send; g->data=data;
    g->peers=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,peer_free);
    g->window=gtk_application_window_new(app); g_object_set_data_full(G_OBJECT(g->window),"gui",g,gui_free);
    gtk_window_set_title(GTK_WINDOW(g->window),"Ethernet Messenger"); gtk_window_set_default_size(GTK_WINDOW(g->window),860,650);
    GtkCssProvider *css=gtk_css_provider_new();
    gtk_css_provider_load_from_data(
        css,
        ".peer-sidebar {"
        "  background-color: alpha(@theme_fg_color, 0.05);"
        "}"
        ".peer-sidebar row {"
        "  border-radius: 8px;"
        "  margin: 4px;"
        "}"
        ".peer-sidebar row:selected {"
        "  background: #1f84d6;"
        "}"
        ".peer-sidebar row:selected label {"
        "  color: white;"
        "}"
        ".peer-sidebar row:selected .dim-label {"
        "  color: rgba(255,255,255,0.82);"
        "}"
        ".online {"
        "  color: #18794e;"
        "  font-weight: 600;"
        "}"
        ".offline {"
        "  color: #6b7280;"
        "  opacity: 1;"
        "}"
        ".peer-sidebar row:selected .online {"
        "  color: #ecfff3;"
        "}"
        ".peer-sidebar row:selected .offline {"
        "  color: rgba(255,255,255,0.72);"
        "}"
        ,
        -1
    );
    gtk_style_context_add_provider_for_display(gtk_widget_get_display(g->window),GTK_STYLE_PROVIDER(css),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION); g_object_unref(css);
    GtkWidget *root=gtk_box_new(GTK_ORIENTATION_VERTICAL,0); gtk_window_set_child(GTK_WINDOW(g->window),root);
    GtkWidget *header=gtk_box_new(GTK_ORIENTATION_VERTICAL,5); margins(header,18);
    GtkWidget *title=label("Ethernet Messenger"); gtk_widget_add_css_class(title,"title-1"); gtk_box_append(GTK_BOX(header),title);
    char *identity=g_strdup_printf("Local device: %s\nMAC: %s",name,g->local_mac); gtk_box_append(GTK_BOX(header),label(identity)); g_free(identity);
    gtk_box_append(GTK_BOX(root),header); gtk_box_append(GTK_BOX(root),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    GtkWidget *body=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0); gtk_widget_set_vexpand(body,TRUE); gtk_box_append(GTK_BOX(root),body);
    GtkWidget *left=gtk_box_new(GTK_ORIENTATION_VERTICAL,5); gtk_widget_set_size_request(left,245,-1); gtk_widget_add_css_class(left,"peer-sidebar");
    GtkWidget *known=label("KNOWN DEVICES"); margins(known,12); gtk_box_append(GTK_BOX(left),known);
    g->sidebar=gtk_list_box_new(); gtk_widget_add_css_class(g->sidebar,"peer-sidebar"); gtk_list_box_set_selection_mode(GTK_LIST_BOX(g->sidebar),GTK_SELECTION_SINGLE);
    GtkWidget *side_scroll=gtk_scrolled_window_new(); gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(side_scroll),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC); gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(side_scroll),g->sidebar); gtk_widget_set_vexpand(side_scroll,TRUE); gtk_box_append(GTK_BOX(left),side_scroll);
    gtk_box_append(GTK_BOX(body),left); gtk_box_append(GTK_BOX(body),gtk_separator_new(GTK_ORIENTATION_VERTICAL));
    GtkWidget *right=gtk_box_new(GTK_ORIENTATION_VERTICAL,0); gtk_widget_set_hexpand(right,TRUE); gtk_box_append(GTK_BOX(body),right);
    GtkWidget *chat_header=gtk_box_new(GTK_ORIENTATION_VERTICAL,5); margins(chat_header,16);
    g->heading=label(""); gtk_widget_add_css_class(g->heading,"title-2"); gtk_box_append(GTK_BOX(chat_header),g->heading);
    g->detail=label(""); gtk_widget_add_css_class(g->detail,"dim-label"); gtk_box_append(GTK_BOX(chat_header),g->detail); gtk_box_append(GTK_BOX(right),chat_header);
    gtk_box_append(GTK_BOX(right),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    g->stack=gtk_stack_new(); gtk_widget_set_vexpand(g->stack,TRUE); gtk_box_append(GTK_BOX(right),g->stack);
    g->empty=gtk_label_new(""); gtk_widget_add_css_class(g->empty,"dim-label"); gtk_stack_add_named(GTK_STACK(g->stack),g->empty,"empty");
    g->chat=gtk_text_view_new(); gtk_text_view_set_editable(GTK_TEXT_VIEW(g->chat),FALSE); gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(g->chat),FALSE); gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(g->chat),GTK_WRAP_WORD_CHAR); gtk_text_view_set_left_margin(GTK_TEXT_VIEW(g->chat),16); gtk_text_view_set_right_margin(GTK_TEXT_VIEW(g->chat),16); gtk_text_view_set_top_margin(GTK_TEXT_VIEW(g->chat),16);
    GtkWidget *scroll=gtk_scrolled_window_new(); gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll),g->chat); gtk_stack_add_named(GTK_STACK(g->stack),scroll,"chat");
    gtk_box_append(GTK_BOX(right),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    GtkWidget *compose=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8); margins(compose,14); gtk_box_append(GTK_BOX(right),compose);
    g->entry=gtk_entry_new(); gtk_widget_set_hexpand(g->entry,TRUE); gtk_box_append(GTK_BOX(compose),g->entry);
    g->send_button=gtk_button_new_with_label("Send"); gtk_widget_add_css_class(g->send_button,"suggested-action"); gtk_box_append(GTK_BOX(compose),g->send_button);
    if (demo) { GtkWidget *panel=demo_panel(g); margins(panel,12); gtk_box_append(GTK_BOX(root),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL)); gtk_box_append(GTK_BOX(root),panel); }
    gtk_box_append(GTK_BOX(root),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    g->status=label(demo ? "Test mode" : "Waiting for relay — backend not connected"); margins(g->status,12); gtk_widget_add_css_class(g->status,"dim-label"); gtk_box_append(GTK_BOX(root),g->status);
    g_signal_connect(g->sidebar,"row-selected",G_CALLBACK(selection_changed),g); g_signal_connect(g->entry,"changed",G_CALLBACK(entry_changed),g); g_signal_connect(g->entry,"activate",G_CALLBACK(entry_activate),g); g_signal_connect(g->send_button,"clicked",G_CALLBACK(send_clicked),g);
    if (demo) gui_update_devices(g,test_devices,2); else refresh(g);
    return g;
}
void gui_present(Gui *g) { gtk_window_present(GTK_WINDOW(g->window)); }
