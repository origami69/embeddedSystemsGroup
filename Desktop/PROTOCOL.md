# Desktop communication through the existing firmware

The current `Core/Src/main.c` implements a transparent Ethernet learning bridge.
It learns source MAC addresses, forwards known unicast destinations, and floods
broadcast/unknown destinations to other enabled ports. It does not parse our
application payload or generate registration responses/device lists. Drivers
provide STM32 and W5500 access, not an application messaging protocol.

All discovery and messaging below runs between desktop applications. No firmware
changes are required for this packet format. The firmware currently defines
`PORT_COUNT` as **2**: the desktop supports two remote peers, but the third physical
port cannot work until firmware enables and validates it.

## Wire format

Frames omit preamble/FCS; NICs/controllers handle those. Integers are big endian.

| Offset | Bytes | Meaning |
|---|---|---|
| 0 | 6 | Destination MAC |
| 6 | 6 | Source computer MAC |
| 12 | 2 | EtherType `0x88B5` |
| 14 | 2 | Payload length, excluding Ethernet padding |
| 16 | 4 | ASCII `ESG2` |
| 20 | 1 | Desktop message type |
| 21 | variable | UTF-8 content |

`ether.c` supplies the Ethernet header, length, and minimum-60-byte padding.
`protocol.c` encodes/validates the payload starting at byte 16. This replaces the
old ESG1 format and assumptions about a board-managed PEERS protocol. All GUI
instances must use this version. Ordinary traffic remains transparent to firmware.

| Type | Value | Destination | Content |
|---|---|---|---|
| HELLO | 1 | Broadcast FF:FF:FF:FF:FF:FF | Computer name, 1–63 UTF-8 bytes |
| TEXT | 3 | Selected peer MAC | Text, 1–1400 UTF-8 bytes |
| BYE | 5 | Broadcast | Empty |

Names/text reject embedded NUL and invalid UTF-8. Unknown types, truncated payloads,
invalid lengths, self-originated messages and frames for other computers are
ignored. Broadcast TEXT is ignored. Ethernet padding is excluded using the length
field. `ethertest` uses the same outer length framing but sends arbitrary strings;
it is a low-level forwarding diagnostic, not a GUI chat client.

## Discovery and lifetime

Send HELLO at startup and every two seconds. HELLO identifies a peer by source
MAC and refreshes its name and presence. At most two remote peers are active.
Peers expire after seven seconds without HELLO or addressed TEXT; a graceful app
exit sends a best-effort BYE. A reconnect reuses the GUI conversation by MAC;
history remains in memory until the local app exits. A new peer normally appears
within two seconds. There are no board registration requests or IP/DHCP requirements.

A nonblocking capture is polled every 20 ms with at most 32 receive attempts per
GTK iteration. All GUI callbacks and transport access run on the GTK main thread.
Capture errors clear active peers and display an error; restart after correcting
permissions/interface problems. Closing the GUI removes its timer and closes capture.
Nonblocking receive follows [libpcap's documented behavior](https://man7.org/linux/man-pages/man3/pcap_setnonblock.3pcap.html).

Sending means accepted by the local capture API, not acknowledged by the receiver.
There is no delivery retry, authentication, encryption, file transfer, or persistent
history. Presence is a timeout estimate. A saturated or disconnected switch can
lose packets. Unknown peers' TEXT is ignored until their HELLO has been received.

## Build and run

Install GTK 4, pkg-config, a C compiler, and libpcap development files (Npcap runtime
and SDK on Windows). On macOS the system SDK supplies libpcap; GTK/pkg-config can
be installed using Homebrew. On Linux install GTK 4 and libpcap development packages.

```sh
cd Desktop
make
make test
./messenger
```

Windows/macOS automatically choose a wired adapter or present a chooser. The backend
maps its MAC to a capture device, including the Npcap adapter GUID on Windows.
Linux users can select a capture device explicitly. On Windows pass Npcap SDK include
and library directories through `PCAP_CFLAGS` and `LDFLAGS`; the Makefile links wpcap,
Packet, iphlpapi and ws2_32. Windows/Linux builds still need platform verification.

```sh
./ethertest list
./messenger --interface en5 --name "Computer A"
./messenger --mac 02:11:22:33:44:55 --name "Computer A"
```

Replace en5 with the device shown by `ethertest list`. `--mac` alone selects a real
adapter with that address; with `--interface`, it overrides the transmitted source
address. Prefer the actual adapter address. Capture/injection requires OS packet
capture permissions; opening failures appear in the application status.

There is no `--test` GUI simulation flag. `make test` uses fake transport/GUI hooks
and exercises the actual backend without opening a capture device or display.

## Hardware acceptance checks

1. Flash the existing firmware, connect two PCs to its enabled ports, and run
   `ethertest recv <iface> --ignore-self` on one and
   `ethertest send <iface> <other-MAC> hello` on the other. Repeat in reverse.
2. Start messenger on both PCs. Verify names appear, then exchange text both ways.
3. Close/reopen one app; verify offline/online state and retained conversation.
   Unplug a cable and allow seven seconds for expiry, then reconnect.
4. Test a 1400-byte message and simultaneous sends. Larger messages should be
   rejected with a visible error, not silently truncated.
5. After the firmware owner enables port three and verifies RAM usage, test all six
   directed PC pairs and simultaneous discovery. Desktop changes cannot activate
   the disabled firmware port.

The root README predates this integration; use this file for current desktop
behavior. Firmware build-source exclusions and hardware faults remain outside the
Desktop implementation.
