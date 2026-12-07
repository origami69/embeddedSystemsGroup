#include "backend.h"
#include "ether.h"
#include "protocol.h"
#include <string.h>

typedef struct { char *mac, *name; gint64 seen; } Remote;
typedef struct {
    Gui *gui;
    EtherHandle *ether;
    char *name;
    guint timer;
    gint64 hello;
    Remote peers[2];
} Backend;
static const guint8 broadcast[6]={255,255,255,255,255,255};

static gboolean transmit(Backend *b,const guint8 dst[6],guint8 type,const char *text)
{
    GBytes *message=relay_message(type,text);
    if (!message) return FALSE;
    gsize n; const void *p=g_bytes_get_data(message,&n);
    gboolean ok=ether_send(b->ether,dst,p,n)==0;
    g_bytes_unref(message); return ok;
}
static void snapshot(Backend *b)
{
    Device devices[2]; gsize n=0;
    for (int i=0;i<2;i++) if (b->peers[i].mac)
        devices[n++]=(Device){b->peers[i].mac,b->peers[i].name};
    gui_update_devices(b->gui,devices,n);
}
static void remove_peer(Remote *p)
{ g_free(p->mac); g_free(p->name); memset(p,0,sizeof *p); }
static gboolean send_text(const char *mac,const char *message,gpointer data,GError **error)
{
    Backend *b=data; guint8 dst[6];
    if (!b->ether || !relay_mac_parse(mac,dst)) goto failed;
    if (strlen(message)>RELAY_MAX_TEXT) {
        g_set_error_literal(error,g_quark_from_static_string("ethernet"),1,"Message exceeds 1400 UTF-8 bytes.");
        return FALSE;
    }
    if (transmit(b,dst,RELAY_TEXT,message)) return TRUE;
failed:
    g_set_error_literal(error,g_quark_from_static_string("ethernet"),1,
                        b->ether ? ether_error(b->ether) : "Ethernet connection unavailable. Restart the app to reconnect.");
    return FALSE;
}
static gboolean poll_network(gpointer data)
{
    Backend *b=data; gint64 now=g_get_monotonic_time(); gboolean changed=FALSE;
    for (int i=0;i<2;i++) if (b->peers[i].mac && now-b->peers[i].seen>=7*G_USEC_PER_SEC) {
        remove_peer(&b->peers[i]); changed=TRUE;
    }
    /* Bound work per GTK iteration, and never block waiting for input. */
    for (int k=0;k<32;k++) {
        guint8 src[6],dst[6],packet[ETHER_MAX_PAYLOAD];
        int n=ether_recv(b->ether,src,dst,packet,sizeof packet);
        if (n==-2) break;
        if (n<0) {
            char *error=g_strdup(ether_error(b->ether));
            for (int i=0;i<2;i++) remove_peer(&b->peers[i]);
            snapshot(b); gui_set_status(b->gui,error); g_free(error);
            ether_close(b->ether); b->ether=NULL; b->timer=0; return G_SOURCE_REMOVE;
        }
        const guint8 *local=ether_local_mac(b->ether);
        if (!memcmp(src,local,6) || (memcmp(dst,local,6) && memcmp(dst,broadcast,6))) continue;
        char *mac=relay_mac_format(src); guint8 checked[6],type; char *text=NULL;
        if (!relay_mac_parse(mac,checked) || !relay_decode(packet,n,&type,&text)) { g_free(mac); continue; }
        Remote *peer=NULL,*empty=NULL;
        for (int i=0;i<2;i++) {
            if (b->peers[i].mac && !strcmp(mac,b->peers[i].mac)) peer=&b->peers[i];
            if (!b->peers[i].mac) empty=&b->peers[i];
        }
        if (type==RELAY_HELLO) {
            if (!peer && empty) { peer=empty; peer->mac=g_strdup(mac); }
            if (peer) {
                if (!peer->name || strcmp(peer->name,text)) {
                    g_free(peer->name); peer->name=g_strdup(text); changed=TRUE;
                }
                peer->seen=now;
            }
        } else if (type==RELAY_BYE && peer) { remove_peer(peer); changed=TRUE; }
        else if (type==RELAY_TEXT && peer && !memcmp(dst,local,6)) {
            if (changed) { snapshot(b); changed=FALSE; }
            peer->seen=now; gui_receive(b->gui,mac,text);
        }
        g_free(mac); g_free(text);
    }
    if (changed) snapshot(b);
    if (now-b->hello>=2*G_USEC_PER_SEC) {
        b->hello=now;
        if (!transmit(b,broadcast,RELAY_HELLO,b->name)) gui_set_status(b->gui,ether_error(b->ether));
    }
    return G_SOURCE_CONTINUE;
}
static void cleanup(gpointer data)
{
    Backend *b=data;
    if (b->timer) g_source_remove(b->timer);
    if (b->ether) { transmit(b,broadcast,RELAY_BYE,NULL); ether_close(b->ether); }
    for (int i=0;i<2;i++) remove_peer(&b->peers[i]);
    g_free(b->name); g_free(b);
}
Gui *backend_open(GtkApplication *app,const char *name,const char *mac,const char *interface)
{
    guint8 address[6]={0}; char error[ETHER_ERRBUF_SIZE];
    if ((!mac && !interface) || (mac && !relay_mac_parse(mac,address))) return NULL;
    EtherHandle *ether=interface ? ether_open(interface,mac ? address : NULL,error) : ether_open_mac(address,error);
    if (ether && ether_nonblock(ether)!=0) {
        g_strlcpy(error,ether_error(ether),sizeof error); ether_close(ether); ether=NULL;
    }
    /* Keep an error window available even if capture permissions are missing. */
    char *identity=ether ? relay_mac_format(ether_local_mac(ether)) : g_strdup(mac ? mac : "02:00:00:00:00:01");
    Backend *b=g_new0(Backend,1); b->ether=ether; b->name=g_strdup(name);
    b->gui=gui_new(app,name,identity,ether ? send_text : NULL,b); g_free(identity);
    if (!b->gui) { cleanup(b); return NULL; }
    gui_set_backend_cleanup(b->gui,cleanup);
    if (!ether) gui_set_status(b->gui,error);
    else {
        gui_set_status(b->gui,"Discovering computers on Ethernet…");
        b->timer=g_timeout_add(20,poll_network,b);
        poll_network(b);
    }
    return b->gui;
}
