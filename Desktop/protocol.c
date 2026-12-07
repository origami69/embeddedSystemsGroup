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
GBytes *relay_frame(guint8 type,const guint8 dst[6],const guint8 src[6],const void *payload,gsize n)
{
    if (n>RELAY_MAX_FRAME-RELAY_HEADER) return NULL;
    guint8 *f=g_malloc(RELAY_HEADER+n);
    memcpy(f,dst,6); memcpy(f+6,src,6); f[12]=0x88; f[13]=0xb5;
    memcpy(f+14,"ESG1",4); f[18]=type; f[19]=(guint8)(n>>8); f[20]=(guint8)n;
    if (n) memcpy(f+RELAY_HEADER,payload,n);
    return g_bytes_new_take(f,RELAY_HEADER+n);
}
gboolean relay_decode(const guint8 *f,gsize n,guint8 *type,const guint8 **payload,gsize *size)
{
    if (n<RELAY_HEADER || n>RELAY_MAX_FRAME || f[12]!=0x88 || f[13]!=0xb5 || memcmp(f+14,"ESG1",4)) return FALSE;
    *size=((gsize)f[19]<<8)|f[20];
    if (*size!=n-RELAY_HEADER || f[18]<RELAY_HELLO || f[18]>RELAY_ERROR) return FALSE;
    *type=f[18]; *payload=f+RELAY_HEADER; return TRUE;
}
