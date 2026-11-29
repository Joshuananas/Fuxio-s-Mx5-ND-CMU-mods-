#include <dbus/dbus.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define SVC "com.jci.nms"
#define OBJ "/com/jci/nms"
#define IFACE "com.jci.nms"

static DBusConnection *conn;

static int call_simple(const char *method, int argc, int *ints) {
    DBusMessage *m = dbus_message_new_method_call(SVC, OBJ, IFACE, method);
    DBusMessageIter it;
    dbus_message_iter_init_append(m, &it);
    for (int i = 0; i < argc; i++)
        dbus_message_iter_append_basic(&it, DBUS_TYPE_INT32, &ints[i]);
    DBusError e; dbus_error_init(&e);
    DBusMessage *r = dbus_connection_send_with_reply_and_block(conn, m, 5000, &e);
    dbus_message_unref(m);
    if (!r) { printf("ERR %s\n", e.message); dbus_error_free(&e); return -1; }
    DBusMessageIter ri; dbus_message_iter_init(r, &ri);
    int ret = -1;
    if (dbus_message_iter_get_arg_type(&ri) == DBUS_TYPE_INT32)
        dbus_message_iter_get_basic(&ri, &ret);
    printf("ret=%d\n", ret);
    dbus_message_unref(r);
    return ret;
}

static int getcreds() {
    DBusMessage *m = dbus_message_new_method_call(SVC, OBJ, IFACE, "AP_WIFI_GetCredentials");
    DBusError e; dbus_error_init(&e);
    DBusMessage *r = dbus_connection_send_with_reply_and_block(conn, m, 5000, &e);
    dbus_message_unref(m);
    if (!r) { printf("ERR %s\n", e.message); dbus_error_free(&e); return -1; }
    DBusMessageIter ri, st;
    dbus_message_iter_init(r, &ri);
    dbus_message_iter_recurse(&ri, &st);
    for (int i = 0; i < 4; i++) {
        const char *s = "";
        if (dbus_message_iter_get_arg_type(&st) == DBUS_TYPE_STRING)
            dbus_message_iter_get_basic(&st, &s);
        printf("str%d=\"%s\"\n", i, s);
        dbus_message_iter_next(&st);
    }
    dbus_uint32_t u; int v;
    dbus_message_iter_get_basic(&st, &u); printf("u=%u\n", u);
    for (int i = 0; i < 3; i++) { dbus_message_iter_next(&st); dbus_message_iter_get_basic(&st, &v); printf("i=%d\n", v); }
    dbus_message_iter_next(&st); dbus_message_iter_get_basic(&st, &u); printf("u=%u\n", u);
    dbus_message_iter_next(&st); dbus_message_iter_get_basic(&st, &u); printf("u=%u\n", u);
    dbus_message_iter_next(&ri);
    int ret = -1; dbus_message_iter_get_basic(&ri, &ret); printf("ret=%d\n", ret);
    dbus_message_unref(r);
    return 0;
}

static int setwpa(const char *ssid, const char *psk, int chan) {
    DBusMessage *m = dbus_message_new_method_call(SVC, OBJ, IFACE, "AP_SetWpaProfile");
    DBusMessageIter it, ap, wc;
    dbus_message_iter_init_append(m, &it);
    dbus_message_iter_open_container(&it, DBUS_TYPE_STRUCT, NULL, &ap);
    dbus_message_iter_append_basic(&ap, DBUS_TYPE_STRING, &ssid);
    dbus_uint32_t hw = 103, ch = chan, mx = 5, ina = 5;
    dbus_message_iter_append_basic(&ap, DBUS_TYPE_UINT32, &hw);
    dbus_message_iter_append_basic(&ap, DBUS_TYPE_UINT32, &ch);
    dbus_message_iter_append_basic(&ap, DBUS_TYPE_UINT32, &mx);
    dbus_message_iter_append_basic(&ap, DBUS_TYPE_UINT32, &ina);
    dbus_message_iter_close_container(&it, &ap);
    dbus_message_iter_open_container(&it, DBUS_TYPE_STRUCT, NULL, &wc);
    dbus_int32_t wpa = 2;
    dbus_message_iter_append_basic(&wc, DBUS_TYPE_INT32, &wpa);
    dbus_message_iter_append_basic(&wc, DBUS_TYPE_STRING, &psk);
    dbus_message_iter_close_container(&it, &wc);
    DBusError e; dbus_error_init(&e);
    DBusMessage *r = dbus_connection_send_with_reply_and_block(conn, m, 5000, &e);
    dbus_message_unref(m);
    if (!r) { printf("ERR %s\n", e.message); dbus_error_free(&e); return -1; }
    DBusMessageIter ri; dbus_message_iter_init(r, &ri);
    int ret = -1;
    if (dbus_message_iter_get_arg_type(&ri) == DBUS_TYPE_INT32)
        dbus_message_iter_get_basic(&ri, &ret);
    printf("ret=%d\n", ret);
    dbus_message_unref(r);
    return ret;
}

static int getwpa() {
    DBusMessage *m = dbus_message_new_method_call(SVC, OBJ, IFACE, "AP_GetWpaProfile");
    DBusError e; dbus_error_init(&e);
    DBusMessage *r = dbus_connection_send_with_reply_and_block(conn, m, 5000, &e);
    dbus_message_unref(m);
    if (!r) { printf("ERR %s\n", e.message); dbus_error_free(&e); return -1; }
    DBusMessageIter ri, prof, ap, wc;
    dbus_message_iter_init(r, &ri);
    dbus_message_iter_recurse(&ri, &prof);
    dbus_message_iter_recurse(&prof, &ap);
    const char *ssid = ""; dbus_message_iter_get_basic(&ap, &ssid);
    printf("ssid=\"%s\"\n", ssid);
    dbus_message_iter_next(&prof);
    dbus_message_iter_recurse(&prof, &wc);
    int wpa = 0; dbus_message_iter_get_basic(&wc, &wpa);
    dbus_message_iter_next(&wc);
    const char *psk = ""; dbus_message_iter_get_basic(&wc, &psk);
    printf("wpa=%d phrase=\"%s\"\n", wpa, psk);
    dbus_message_unref(r);
    return 0;
}

int main(int argc, char **argv) {
    conn = dbus_bus_get_private(DBUS_BUS_SESSION, NULL);
    if (!conn) { fprintf(stderr, "no bus\n"); return 1; }
    if (argc < 2) { printf("usage: getcreds|getwpa|setwpa SSID PSK [CHAN]|setmode IFC MODE|accstate IFC ST|selprof N|mode IFC\n"); return 2; }
    if (!strcmp(argv[1], "getcreds")) return getcreds();
    if (!strcmp(argv[1], "getwpa")) return getwpa();
    if (!strcmp(argv[1], "setwpa")) return setwpa(argv[2], argv[3], argc > 4 ? atoi(argv[4]) : 6);
    if (!strcmp(argv[1], "setmode")) { int v[2] = {atoi(argv[2]), atoi(argv[3])}; return call_simple("WIFI_SetMode", 2, v); }
    if (!strcmp(argv[1], "accstate")) { int v[2] = {atoi(argv[2]), atoi(argv[3])}; return call_simple("AP_WIFI_SetAccState", 2, v); }
    if (!strcmp(argv[1], "selprof")) { int v[1] = {atoi(argv[2])}; return call_simple("AP_SelectProfile", 1, v); }
    if (!strcmp(argv[1], "mode")) { int v[1] = {atoi(argv[2])}; return call_simple("WIFI_GetMode", 1, v); }
    return 2;
}
