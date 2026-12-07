CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -std=c11
GTK_CFLAGS := $(shell pkg-config --cflags gtk4)
PCAP_CFLAGS ?=
PCAP_LIBS ?= -lpcap
GTK_LIBS := $(shell pkg-config --libs gtk4)
ifeq ($(OS),Windows_NT)
PLATFORM_LIBS = -liphlpapi -lws2_32
PCAP_LIBS = -lwpcap -lPacket
else ifeq ($(shell uname -s),Darwin)
PLATFORM_LIBS = -framework SystemConfiguration -framework CoreFoundation
endif

.PHONY: all clean test
all: messenger ethertest

messenger: backend.c backend.h ether.c ether.h main.c gui.c gui.h protocol.c protocol.h network_identity.c network_identity.h runtime.c runtime.h
	$(CC) $(CFLAGS) $(GTK_CFLAGS) $(PCAP_CFLAGS) backend.c ether.c main.c gui.c protocol.c network_identity.c runtime.c -o $@ $(LDFLAGS) $(GTK_LIBS) $(PCAP_LIBS) $(PLATFORM_LIBS)

ethertest: ether.c ether.h ethertest.c
	$(CC) $(CFLAGS) $(PCAP_CFLAGS) ether.c ethertest.c -o $@ $(LDFLAGS) $(PCAP_LIBS) $(PLATFORM_LIBS)

clean:
	rm -f messenger messenger.exe ethertest ethertest.exe backend_test backend_test.exe

# Fake transport and GUI exercise the real backend without hardware/display.
test:
	$(CC) $(CFLAGS) $(GTK_CFLAGS) backend_test.c protocol.c -o backend_test $(LDFLAGS) $(GTK_LIBS)
	./backend_test
