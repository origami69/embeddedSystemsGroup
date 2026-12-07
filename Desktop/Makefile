CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -std=c11
GTK_CFLAGS := $(shell pkg-config --cflags gtk4)
GTK_LIBS := $(shell pkg-config --libs gtk4)
ifeq ($(OS),Windows_NT)
PLATFORM_LIBS = -liphlpapi -lws2_32
else ifeq ($(shell uname -s),Darwin)
PLATFORM_LIBS = -framework SystemConfiguration -framework CoreFoundation
endif

.PHONY: all clean
all: messenger

messenger: main.c gui.c gui.h protocol.c protocol.h network_identity.c network_identity.h runtime.c runtime.h
	$(CC) $(CFLAGS) $(GTK_CFLAGS) main.c gui.c protocol.c network_identity.c runtime.c -o $@ $(LDFLAGS) $(GTK_LIBS) $(PLATFORM_LIBS)

clean:
	rm -f messenger messenger.exe
