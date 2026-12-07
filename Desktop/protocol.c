#include "protocol.h"
#include <string.h>
gboolean relay_mac_parse(const char *s, guint8 mac[6])
{
    if (!s || strlen(s)!=17) return FALSE;
    for (int i=0;i<6;i++) {
        int a=g_ascii_xdigit_value(s[i*3]), b=g_ascii_xdigit_value(s[i*3+1]);
        if (a<0 || b<0 || (i<5 && s[i*3+2]!=':')) return FALSE;
        mac[i]=(guint8)((a<<4)|b);
    }
    static const guint8 zero[6]={0};
    return !(mac[0]&1) && memcmp(mac,zero,6)!=0;
}
char *relay_mac_format(const guint8 mac[6])
{
    return g_strdup_printf("%02X:%02X:%02X:%02X:%02X:%02X",mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
}
static gboolean valid(guint8 type,const guint8 *text,gsize n)
{
    if (type==RELAY_BYE) return n==0;
    gsize limit=type==RELAY_HELLO ? 63 : type==RELAY_TEXT ? RELAY_MAX_TEXT : 0;
    return n>0 && n<=limit && text && !memchr(text,0,n) && g_utf8_validate((const char *)text,n,NULL);
}
GBytes *relay_message(guint8 type,const char *text)
{
    gsize n=text ? strlen(text) : 0;
    if (!valid(type,(const guint8 *)text,n)) return NULL;
    guint8 *p=g_malloc(n+5);
    memcpy(p,"ESG2",4); p[4]=type;
    if (n) memcpy(p+5,text,n);
    return g_bytes_new_take(p,n+5);
}
gboolean relay_decode(const guint8 *p,gsize n,guint8 *type,char **text)
{
    if (!p || n<5 || memcmp(p,"ESG2",4) || !valid(p[4],p+5,n-5)) return FALSE;
    *type=p[4]; *text=g_strndup((const char *)p+5,n-5); return TRUE;
}
