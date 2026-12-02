CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -std=c11
GTK_CFLAGS := $(shell pkg-config --cflags gtk4)
GTK_LIBS := $(shell pkg-config --libs gtk4)

messenger: main.c gui.c gui.h
	$(CC) $(CFLAGS) $(GTK_CFLAGS) main.c gui.c -o $@ $(GTK_LIBS)

.PHONY: clean
clean:
	rm -f messenger
