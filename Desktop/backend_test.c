/* Deterministic backend tests: fake capture and GUI, no NIC or display needed. */
#include "backend.c"
struct EtherHandle { guint8 mac[6]; };
struct Gui { int peers, received; };
static guint8 incoming_src[6]={2,0,0,0,0,2},incoming_dst[6];
static GBytes *incoming;
static int sent;
const uint8_t *ether_local_mac(const EtherHandle *h) { return h->mac; }
int ether_send(EtherHandle *h,const uint8_t dst[6],const void *p,size_t n)
{ (void)h; (void)dst; guint8 t; char *s; g_assert_true(relay_decode(p,n,&t,&s)); g_free(s); sent++; return 0; }
int ether_recv(EtherHandle *h,uint8_t src[6],uint8_t dst[6],void *p,size_t cap)
{ (void)h; if (!incoming) return -2; gsize n; const void *bytes=g_bytes_get_data(incoming,&n); g_assert_cmpuint(n,<=,cap); memcpy(p,bytes,n); memcpy(src,incoming_src,6); memcpy(dst,incoming_dst,6); g_bytes_unref(incoming); incoming=NULL; return (int)n; }
const char *ether_error(EtherHandle *h) { (void)h; return "fake error"; }
void ether_close(EtherHandle *h) { (void)h; }
int ether_nonblock(EtherHandle *h) { (void)h; return 0; }
EtherHandle *ether_open(const char *i,const uint8_t *m,char *e) { (void)i;(void)m;(void)e;return NULL; }
EtherHandle *ether_open_mac(const uint8_t *m,char *e) { (void)m;(void)e;return NULL; }
Gui *gui_new(GtkApplication *a,const char *n,const char *m,GuiSendFunc f,gpointer d)
{ (void)a;(void)n;(void)m;(void)f;(void)d;return NULL; }
void gui_set_backend_cleanup(Gui *g,GDestroyNotify f) { (void)g;(void)f; }
void gui_set_status(Gui *g,const char *s) { (void)g;(void)s; }
gboolean gui_update_devices(Gui *g,const Device *d,gsize n) { (void)d;g->peers=n;return TRUE; }
gboolean gui_receive(Gui *g,const char *m,const char *s) { (void)m;g_assert_cmpstr(s,==,"hello");g->received++;return TRUE; }
static void feed(Backend *b,guint8 type,const char *text,const guint8 dst[6])
{ incoming=relay_message(type,text); g_assert_nonnull(incoming); memcpy(incoming_dst,dst,6); poll_network(b); }
int main(void)
{
    EtherHandle h={{2,0,0,0,0,1}}; Gui gui={0}; Backend b={0};
    b.ether=&h;b.gui=&gui;b.name="local";
    feed(&b,RELAY_HELLO,"remote",broadcast); g_assert_cmpint(gui.peers,==,1); g_assert_cmpint(sent,>,0);
    feed(&b,RELAY_TEXT,"hello",h.mac); g_assert_cmpint(gui.received,==,1);
    feed(&b,RELAY_TEXT,"hello",broadcast); g_assert_cmpint(gui.received,==,1);
    guint8 other[6]={2,0,0,0,0,99}; feed(&b,RELAY_TEXT,"hello",other); g_assert_cmpint(gui.received,==,1);
    feed(&b,RELAY_BYE,NULL,broadcast); g_assert_cmpint(gui.peers,==,0);
    feed(&b,RELAY_TEXT,"hello",h.mac); g_assert_cmpint(gui.received,==,1);
    feed(&b,RELAY_HELLO,"remote",broadcast); g_assert_cmpint(gui.peers,==,1);
    for(int i=0;i<2;i++) if(b.peers[i].mac) b.peers[i].seen-=8*G_USEC_PER_SEC;
    poll_network(&b); g_assert_cmpint(gui.peers,==,0);
    memcpy(incoming_src,h.mac,6); feed(&b,RELAY_HELLO,"self",broadcast); g_assert_cmpint(gui.peers,==,0);
    guint8 type;char *text=NULL;
    g_assert_false(relay_decode((const guint8 *)"ESG1xxx",7,&type,&text));
    g_assert_false(relay_decode((const guint8 *)"ESG2\003a\0b",8,&type,&text));
    g_assert_false(relay_decode((const guint8 *)"ESG2\001\xff",6,&type,&text));
    g_assert_false(relay_decode((const guint8 *)"ESG2\005x",6,&type,&text));
    g_assert_null(relay_message(RELAY_TEXT,""));
    char large[1402];memset(large,'a',1401);large[1401]=0;
    g_assert_null(relay_message(RELAY_TEXT,large));large[1400]=0;
    GBytes *max=relay_message(RELAY_TEXT,large);g_assert_nonnull(max);g_bytes_unref(max);
    GError *error=NULL;large[1400]='a';
    g_assert_false(send_text("02:00:00:00:00:02",large,&b,&error));g_assert_nonnull(error);g_clear_error(&error);
    g_print("Backend discovery, routing, expiry, self-filtering and protocol validation passed.\n");
    return 0;
}
