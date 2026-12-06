# 3-Way Ethernet Switch

### STM32F401 stm32cube setup:

Install and apply patch:

https://www.st.com/en/embedded-software/stm32cubef4.html

Now you have to link this by including the CMSIS in the MCU/MPU GCC COMPILER and adding to the include path these two or wherever you downloaded

C:\ST\STM32CubeIDE_2.3.0\stm32cubef4-v1-28-3\STM32Cube_FW_F4_V1.28.0\Drivers\CMSIS\Include

C:\ST\STM32CubeIDE_2.3.0\stm32cubef4-v1-28-3\STM32Cube_FW_F4_V1.28.0\Drivers\CMSIS\Device\ST\STM32F4xx\Include

## CS435: Embedded Systems

### Project Overview

The goal of this project is to design and implement a three-port Ethernet relay using an STM32 NUCLEO-F401RE microcontroller. The system allows computers to communicate with one another over Ethernet without requiring a traditional Ethernet switch or router.

The Nucleo communicates with three W5500 Ethernet modules using the Serial Peripheral Interface (SPI). Each Ethernet module is connected to a separate computer, allowing the microcontroller to act as a central relay responsible for discovering connected devices, maintaining a MAC address table, and forwarding Ethernet frames.

Although the system supports a maximum of three simultaneously connected computers, it can accommodate additional computers over time as devices connect and disconnect.

### How It Works

Each computer runs a desktop messaging application developed in C using GTK 4. The application maintains a dynamic hash map containing the MAC addresses, connection statuses, and conversation histories of all devices discovered during the application session.

#### Device Discovery

1. A computer connects to one of the W5500 Ethernet modules.
2. The computer transmits a registration packet to the Nucleo.
3. The Nucleo extracts the source MAC address and associates it with the corresponding Ethernet port.
4. The Nucleo broadcasts its updated active device table to all connected computers.
5. Each computer updates its local hash map and adds any newly discovered devices to the messaging application's sidebar.

When a computer disconnects, the Nucleo updates its device table and broadcasts the changes to the remaining computers. The disconnected device remains visible in the application's sidebar but is marked inactive.

If a previously discovered computer reconnects, its existing conversation becomes active again without losing its message history.

#### Message Transmission

1. The user selects a destination computer from the application's sidebar.
2. The application retrieves the destination MAC address from its hash map.
3. An Ethernet frame containing the message and destination MAC address is transmitted to the sender's W5500 Ethernet module.
4. The Nucleo receives the frame through SPI and determines its intended destination using its MAC-to-port mapping.
5. The Nucleo forwards the frame through the appropriate Ethernet module.
6. The destination computer receives the message and displays it in the corresponding conversation.

#### File Transfer

The system is also intended to support file transfers between connected computers. Files will be divided into smaller chunks and transmitted across multiple Ethernet frames. The receiving computer will reassemble the chunks to reconstruct the original file.

The Nucleo will forward file data using the same MAC-address-based forwarding logic used for text messages.

### Hardware

- STM32 NUCLEO-F401RE microcontroller
- Three W5500 Ethernet modules
- Up to three simultaneously connected computers
- Three Ethernet cables
- SPI and GPIO connections
- Appropriate power supply for the Ethernet modules

### Software

- C programming language
- GTK 4 graphical user interface
- GLib hash tables for device and conversation management
- STM32 firmware
- SPI communication
- W5500 MACRAW mode
- Raw Ethernet frame transmission and reception
- Custom device discovery and communication protocol

### Application Features

- Sidebar displaying all discovered computers
- Dynamic MAC address discovery
- Active and inactive connection indicators
- Individual conversation histories
- Timestamped incoming and outgoing messages
- Unread message counters
- Automatic recognition of previously connected devices
- Disabled message transmission to inactive devices
- Optional test mode with hardcoded MAC addresses
- Simulated device connections, disconnections, and incoming messages
- Planned file transfer support

All discovered devices and conversation histories are stored in memory for the duration of the application session. Closing the application clears this information.

### Project Objectives

- Implement SPI communication between a microcontroller and multiple Ethernet modules.
- Develop a MAC-address-based Ethernet forwarding system.
- Implement automatic device discovery and MAC address distribution.
- Enable bidirectional communication between three simultaneously connected computers.
- Support additional computers over time through dynamic connection management.
- Develop a graphical interface for sending and receiving messages.
- Implement reliable file transfers between connected computers.
- Evaluate the performance, throughput, and limitations of a microcontroller-based Ethernet relay.
- Demonstrate the fundamental principles of Ethernet switching, embedded systems, and network communication.

### How to Run

#### Prerequisites

- C compiler (GCC or Clang)
- GTK 4
- pkg-config
- Make

#### 1. Install Dependencies

**macOS:**

```bash
brew install gtk4 pkg-config
```

**Ubuntu/Linux:**

```bash
sudo apt update
sudo apt install libgtk-4-dev build-essential pkg-config
```

**Windows:**

Use WSL 2 with Ubuntu and follow the Linux installation instructions. WSLg is required to display the graphical interface through WSL.

#### 2. Build the Application

Navigate to the directory containing the Makefile and compile the application:

```bash
make
```

#### 3. Run the Application

The application supports two operating modes: test mode and hardware mode.

**Test Mode**

```bash
./messenger --test
```

Test mode allows the graphical interface to be tested without connecting to the Nucleo or any Ethernet hardware.

The application includes four hardcoded remote devices that can be individually connected and disconnected using the test controls. A maximum of two remote devices can be active simultaneously, simulating the three-port limitation of the hardware.

Test mode also supports simulated incoming messages and outgoing message logging.

**Hardware Mode**

```bash
./messenger --mac AA:BB:CC:DD:EE:FF
```

Replace the example MAC address with the computer's actual wired Ethernet MAC address.

In hardware mode, the application starts with an empty device list. Once the networking backend is implemented, connected devices will automatically appear in the sidebar as device information is received from the Nucleo.

Remote MAC addresses do not need to be manually configured.

#### 4. Configure Test MAC Addresses (Optional)

The hardcoded test devices are defined in `gui.c`:

```c
static const Device test_devices[] = {
    {"02:00:00:00:00:02", "Computer 2"},
    {"02:00:00:00:00:03", "Computer 3"},
    {"02:00:00:00:00:04", "Computer 4"},
    {"02:00:00:00:00:05", "Computer 5"}
};
```

These values can be modified to test different MAC addresses and device names.

Hardcoded addresses are only used in test mode. During normal hardware operation, remote device information will be provided by the Nucleo.

#### 5. Hardware Setup

Connect the three W5500 Ethernet modules to the NUCLEO-F401RE using SPI. Each module shares the MOSI, MISO, and SCK signals but uses an independent chip-select pin.

Connect each computer to a W5500 module using an Ethernet cable.

The W5500 modules must be configured in MACRAW mode with MAC address filtering disabled to allow the Nucleo to receive and forward Ethernet frames addressed to other computers.

#### 6. Using the Application

1. Launch the application in the desired operating mode.
2. Wait for connected computers to appear in the sidebar or simulate connections using test mode.
3. Select an active computer from the sidebar.
4. Enter a message in the text field.
5. Click **Send** or press Enter.
6. View outgoing and incoming messages in the conversation history.

Active devices are identified by an active status indicator in the sidebar. Disconnected devices are marked inactive but remain accessible so users can view previous conversations.

When an inactive device reconnects, message transmission becomes available again and its existing conversation history is preserved.

#### 7. Raw Ethernet Test Tool (libpcap)

`ethertest` sends and receives raw Ethernet frames using libpcap (Npcap on Windows). Frames use EtherType `0x88B5` (IEEE local experimental) with a 2-byte payload length before the payload.

libpcap ships with macOS. On Linux install `libpcap-dev` (Ubuntu) or `libpcap-devel` (Fedora). On Windows install the Npcap runtime and SDK. `tcpdump` is useful for checking traffic.

```bash
make ethertest
./ethertest list                                   # interfaces and their MACs
./ethertest recv en0                               # print incoming 0x88B5 frames
./ethertest send en0 FF:FF:FF:FF:FF:FF "hello" 3   # broadcast 3 frames
sudo tcpdump -i en0 -e -XX 'ether proto 0x88b5'    # independent check
```

On macOS you need read/write access to `/dev/bpf*` (membership in the `access_bpf` group, which Wireshark sets up) or `sudo`. On Linux run with `sudo` or `sudo setcap cap_net_raw,cap_net_admin=eip ./ethertest`.

### Project Structure

```text
project-root/
├── Desktop
│    ├── main.c
│    ├── gui.c
│    ├── gui.h
│    ├── ether.c
│    ├── ether.h
│    ├── ethertest.c
│    └── Makefile
└── README.md
```

| File | Description |
|---|---|
| `main.c` | Application initialization and operating mode selection |
| `gui.c` | Graphical interface, device management, conversation histories, and test controls |
| `gui.h` | Frontend function declarations and backend integration interface |
| `ether.c` / `ether.h` | Raw Ethernet send/receive over libpcap |
| `ethertest.c` | Command-line tool for testing raw Ethernet frames |
| `Makefile` | Application build configuration |
| `README.md` | Project documentation |

REQUIREMENTS:

GTK - https://www.gtk.org/docs/installations/windows/

NPCAP: https://npcap.com/#download
