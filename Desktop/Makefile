CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -std=c11
GTK_CFLAGS = $(shell pkg-config --cflags gtk4)
GTK_LIBS = $(shell pkg-config --libs gtk4)
PCAP_LIBS ?= -lpcap

all: messenger ethertest

messenger: main.c gui.c gui.h
	$(CC) $(CFLAGS) $(GTK_CFLAGS) main.c gui.c -o $@ $(GTK_LIBS)

# Raw Ethernet test tool (libpcap). -D_DEFAULT_SOURCE exposes getifaddrs/nanosleep under -std=c11 on Linux.
ethertest: ethertest.c ether.c ether.h
	$(CC) $(CFLAGS) -D_DEFAULT_SOURCE ethertest.c ether.c -o $@ $(PCAP_LIBS)

.PHONY: all clean
clean:
	rm -f messenger ethertest
