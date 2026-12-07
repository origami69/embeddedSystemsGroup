# Desktop and firmware protocol, version 1

The frame format is implemented by `Desktop/protocol.c` and the firmware core in `Src/switch_core.c`. The desktop raw Ethernet backend and W5500 hardware adapter are unfinished. Review this contract with the board developer before physical integration.

## Frame format

All multibyte integers use network byte order (big endian). MAC addresses are six bytes in wire order. No C struct packing is used.

| Offset | Size | Field |
|---|---|---|
| 0 | 6 | Destination MAC |
| 6 | 6 | Source MAC |
| 12 | 2 | EtherType `0x88B5` |
| 14 | 4 | Magic/version ASCII `ESG1` |
| 18 | 1 | Message type |
| 19 | 2 | Payload byte length |
| 21 | variable | Payload |

Logical frames are at most 1514 bytes. Preamble and FCS are excluded. The firmware core accepts application frames padded to the Ethernet minimum of 60 bytes excluding FCS, validates the payload length, and forwards the logical application frame. The physical transmit adapter must pad short outgoing frames if the controller does not do so automatically. The desktop decoder expects logical frames; its raw Ethernet receive adapter must validate and remove padding.

Station MACs must be unicast and nonzero. The desktop app automatically reads the wired adapter address and computer name on Windows and macOS. It chooses the only wired adapter or the only connected wired adapter, and offers a picker when multiple candidates remain. Display names contain 1-63 UTF-8 bytes and no NUL; automatic names are shortened at a UTF-8 boundary if necessary. Text contains 1-1400 UTF-8 bytes and no NUL. The GUI trims leading/trailing whitespace when sending.

| Type | Value | Payload and direction |
|---|---|---|
| HELLO | 1 | Computer to broadcast `FF:FF:FF:FF:FF:FF`: display name |
| PEERS | 2 | Board to each registered computer: authoritative device snapshot |
| TEXT | 3 | Registered source to one registered destination: UTF-8 text |
| ERROR | 4 | Board to computer: UTF-8 explanation |

A PEERS payload starts with a one-byte count (0-3), followed by records containing a six-byte MAC, one-byte name length, and name bytes. The core includes the receiving computer's own entry. The GUI displays at most two remote peers. Missing peers become inactive; their conversation history remains in memory.

The board's application control frames use source MAC `02:00:00:00:00:FE`. Each port supports one registered application identity. The core rejects duplicate identities and messages claiming another registered source address. Repeating HELLO with the same identity can update its display name. An unavailable destination produces ERROR. There is no delivery acknowledgment or retry protocol.

## Firmware switching core

The core is plain C11 without GTK, GLib, sockets, dynamic allocation, STM32 registers, or an operating-system dependency. It has three ports, a 32-entry forwarding table, and an eight-frame queue that owns complete packet bytes. Keep the instance in static storage and check the MCU RAM/stack map when linking.

Generic Ethernet traffic learns valid unicast source addresses and updates their port when they move. Known destinations go to their learned port; unknown destinations and multicast/broadcast frames flood to other live ports. Frames never reflect to their ingress port. Link-down removes that port's entries. Nonregistered entries expire after 600 seconds; a full table replaces the oldest nonregistered entry. Registered application identities stay pinned until link-down. EtherType `0x88B5` is reserved for this application protocol; other types use generic switching.

All API calls and callbacks run serially in the main loop. The queue is not safe for concurrent interrupt/main-loop access. Interrupts should only record pending work.

- `sw_init(core, transmit, context)` starts with all ports down. The transmit callback must consume or copy each frame before returning, return false on failure, and never reenter the core.
- `sw_set_link(core, port, up)` tracks zero-based ports 0, 1, and 2. It removes learned state on link-down and sends updated snapshots when a registered peer disconnects. Port generations prevent queued data from an earlier connection being processed after reconnect.
- `sw_tick(core, seconds)` supplies monotonic unsigned 32-bit seconds. Normal wrap is supported. Do not move the clock backwards except for natural wrap.
- `sw_enqueue(core, ingress, frame, size)` copies and bounds-checks a frame. Queue overflow drops the newest frame. The driver must still release/acknowledge its controller receive buffer.
- `sw_process_one(core)` processes one queued frame. Call until it returns `SW_EMPTY`. A rejected packet returns an error; the driver decides whether to drop it or reset its application session.

Statistics record received/forwarded frames, invalid packets, queue drops, stale packets, and transmit failures. A successful transmit callback means locally accepted, not delivered to the remote application. No retry is implied.

## Hardware integration still required

`Src/main.c` initializes and processes the core alongside the existing clock, GPIO, SPI, and reset configuration. It records pending EXTI port bits but does not retrieve Ethernet data or acknowledge W5500 interrupt conditions. Its transmit callback deliberately returns false, and ports remain down until a driver reports their state.

1. Implement/adapt the W5500 SPI driver, initialize MACRAW sockets and buffers, and verify link state. The current setup uses separate SPI1, SPI2, and SPI3 buses; check the pin assignments against actual wiring.
2. In the main-loop service block, call `firmware_switch_link(port, up)` on link transitions and `firmware_switch_receive(port, frame, size)` for complete incoming frames. These hooks are declared in `Inc/switch_firmware.h`. Handle controller receive-buffer wrap and acknowledgment even when the core queue is full.
3. Implement `firmware_transmit()` using the correct controller's transmit buffer and completion/error handling. Account for short-frame padding and controller-busy conditions. Never retain the frame pointer after the callback returns.
4. Provide regular polling/wakeups for link changes without receive interrupts. Review timer accuracy and sleep behavior. Decide how to expire a registered application that exits while its Ethernet link remains up; heartbeat/session expiry is not implemented.
5. Add the desktop raw Ethernet backend, adapter selection, capture filtering, and GTK-main-thread event dispatch using the GUI callbacks. Connect its send callback at desktop startup. Npcap is a possible Windows transport dependency but is not integrated yet.
6. Cross-build/link in STM32CubeIDE, inspect RAM and stack usage, and verify communication on the board. Delivery acknowledgments and reliable desktop file transfer remain future work.

Both CubeIDE configurations exclude `Desktop` from the MCU source build. Native compilation of the portable core does not verify the STM32 entry point, clocks, SPI timing, interrupts, or physical Ethernet behavior. The STM32 target still needs an ARM build and hardware verification.
