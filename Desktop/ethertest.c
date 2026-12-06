/*
 * Command-line tool for testing the raw Ethernet API (ether.h).
 *
 *   ./ethertest list                                  show interfaces
 *   ./ethertest send <iface> <dst-mac> <message> [count]   send a message
 *   ./ethertest recv <iface> [--ignore-self]           print messages as they arrive
 *
 * Use FF:FF:FF:FF:FF:FF as dst-mac to send to everyone (broadcast).
 */
#include "ether.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* sleep_ms(): pause for some milliseconds (different on Windows). */
#ifdef _WIN32
#  include <windows.h>
#  define sleep_ms(ms) Sleep(ms)
#else
#  include <time.h>
static void sleep_ms(int ms) { struct timespec t = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&t, NULL); }
#endif

/* Set to 0 when the user presses Ctrl-C, so the receive loop can stop cleanly. */
static volatile sig_atomic_t running = 1;
static void on_sigint(int s) { (void)s; running = 0; }

/* Print how to use the program. */
static int usage(const char *argv0)
{
    fprintf(stderr,
        "Usage:\n"
        "  %s list\n"
        "  %s send <iface> <dst-mac> <message> [count]\n"
        "  %s recv <iface> [--ignore-self]\n", argv0, argv0, argv0);
    return 1;
}

int main(int argc, char **argv)
{
    char err[ETHER_ERRBUF_SIZE];
    if (argc < 2) return usage(argv[0]);

    /* ---- list: show all interfaces ---- */
    if (!strcmp(argv[1], "list")) {
        if (ether_list_interfaces(err) != 0) { fprintf(stderr, "%s\n", err); return 1; }
        return 0;
    }

    /* ---- send: send a message one or more times ---- */
    if (!strcmp(argv[1], "send") && (argc == 5 || argc == 6)) {
        /* Read the destination MAC. */
        uint8_t dst[6];
        if (ether_parse_mac(argv[3], dst) != 0) { fprintf(stderr, "bad MAC: %s\n", argv[3]); return 1; }

        /* Read the optional count (how many times to send). */
        int count = 1;
        if (argc == 6) {
            char *end;
            long c = strtol(argv[5], &end, 10);
            if (*end || c < 1 || c > 100000) { fprintf(stderr, "bad count: %s\n", argv[5]); return 1; }
            count = (int)c;
        }

        /* Open the interface. */
        EtherHandle *h = ether_open(argv[2], NULL, err);
        if (!h) { fprintf(stderr, "%s\n", err); return 1; }
        char src_s[18], dst_s[18];
        ether_format_mac(ether_local_mac(h), src_s);
        ether_format_mac(dst, dst_s);

        /* Send the message, waiting 200 ms between copies. */
        for (int i = 0; i < count; i++) {
            if (ether_send(h, dst, argv[4], strlen(argv[4])) != 0) {
                fprintf(stderr, "%s\n", ether_error(h)); ether_close(h); return 1;
            }
            printf("sent %s -> %s type 0x%04X: \"%s\"\n", src_s, dst_s, ETHER_TYPE, argv[4]);
            if (i + 1 < count) sleep_ms(200);
        }
        ether_close(h);
        return 0;
    }

    /* ---- recv: print every message until Ctrl-C ---- */
    if (!strcmp(argv[1], "recv") && (argc == 3 || argc == 4)) {
        /* Optional flag to hide packets we sent ourselves. */
        if (argc == 4 && strcmp(argv[3], "--ignore-self") != 0) return usage(argv[0]);
        int ignore_self = argc == 4;

        /* Open the interface. */
        EtherHandle *h = ether_open(argv[2], NULL, err);
        if (!h) { fprintf(stderr, "%s\n", err); return 1; }
        signal(SIGINT, on_sigint);  /* Ctrl-C stops the loop below */
        char me[18];
        ether_format_mac(ether_local_mac(h), me);
        printf("listening on %s (%s) for EtherType 0x%04X, Ctrl-C to stop\n", argv[2], me, ETHER_TYPE);
        fflush(stdout);

        while (running) {
            uint8_t src[6], dst[6];
            char buf[ETHER_MAX_PAYLOAD + 1];  /* +1 for the '\0' we add */

            /* Wait for a packet. -2 means nothing yet, so try again. */
            int n = ether_recv(h, src, dst, buf, ETHER_MAX_PAYLOAD);
            if (n == -2) continue;
            if (n < 0) { fprintf(stderr, "%s\n", ether_error(h)); break; }

            /* Check if we sent this packet ourselves. */
            int self = !memcmp(src, ether_local_mac(h), 6);
            if (self && ignore_self) continue;

            /* Print who sent it, who it's for, and the message. */
            buf[n] = '\0';
            char src_s[18], dst_s[18];
            ether_format_mac(src, src_s);
            ether_format_mac(dst, dst_s);
            printf("recv %s -> %s%s (%d bytes): \"%s\"\n", src_s, dst_s, self ? " [self]" : "", n, buf);
            fflush(stdout);
        }
        ether_close(h);
        return 0;
    }

    return usage(argv[0]);
}
