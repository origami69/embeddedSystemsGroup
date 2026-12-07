# 3-Way Ethernet Switch

## CS435: Embedded Systems

### Project Overview

This project implements a three-port Ethernet relay using an STM32 NUCLEO-F401RE microcontroller. The system is designed to allow computers to communicate over Ethernet without requiring a traditional Ethernet switch or router.

The project consists of two primary components:

- **Embedded Firmware:** STM32 firmware responsible for Ethernet communication, device discovery, MAC address management, and frame forwarding.
- **Desktop Application:** A GTK 4 messaging application that allows connected computers to discover devices and exchange messages.

The Nucleo communicates with three W5500 Ethernet modules using the Serial Peripheral Interface (SPI). Each module connects to a separate computer.

The system is designed to support three simultaneously connected computers while accommodating additional devices over time as computers connect and disconnect.

### Hardware

- STM32 NUCLEO-F401RE microcontroller
- Three W5500 Ethernet modules
- Up to three simultaneously connected computers
- Three Ethernet cables
- SPI and GPIO connections
- Appropriate power supply for the Ethernet modules

### Software and Technologies

**Embedded Firmware**

- C
- STM32CubeIDE
- STM32CubeMX
- STM32 HAL
- CMSIS
- WIZnet W5500 library
- SPI communication
- Direct Memory Access (DMA)
- Hardware interrupts
- W5500 MACRAW mode

**Desktop Application**

- C
- GTK 4
- GLib
- Raw Ethernet communication
- Npcap / libpcap networking
- Custom communication protocol

### System Architecture

The STM32 acts as a central relay between three W5500 Ethernet interfaces. Each connected computer runs an instance of the desktop messaging application.

The intended communication workflow is:

1. A computer connects to a W5500 Ethernet module.
2. The desktop application registers with the STM32.
3. The STM32 associates the computer's MAC address with its Ethernet port.
4. Connected computers receive updated device information.
5. Users select destination computers through the messaging application.
6. The STM32 receives and forwards Ethernet frames to their intended destinations.

The desktop and firmware implementations must use compatible frame formats and device discovery protocols.

### Device Discovery

The desktop application maintains a dynamic collection of discovered devices, including their MAC addresses, connection statuses, and conversation histories.

The intended device discovery behavior includes:

- Automatic discovery of connected computers.
- Distribution of active device information.
- Detection of disconnected computers.
- Recognition of previously connected computers.
- Preservation of conversation histories when devices disconnect and reconnect.

Conversation histories are stored in memory for the duration of the desktop application session.

### Message Transmission

1. The user selects an active destination computer.
2. The desktop application retrieves the destination MAC address.
3. An Ethernet frame containing the message is transmitted.
4. The STM32 receives the frame through a W5500 module.
5. The firmware determines the destination Ethernet port.
6. The frame is forwarded to the destination computer.
7. The receiving application displays the message in the appropriate conversation.

### File Transfer

File transfer is a planned extension of the messaging system.

Files would be divided into smaller chunks, transmitted across multiple Ethernet frames, and reassembled by the receiving computer.

### Desktop Application Features

- Dynamic device sidebar
- Active and inactive connection indicators
- Individual conversation histories
- Timestamped incoming and outgoing messages
- Unread message counters
- Recognition of previously connected devices
- Disabled message transmission to inactive devices
- Independent GUI test mode
- Simulated device connections and disconnections
- Simulated incoming messages
- Planned file transfer support

### Project Structure

```text
embeddedSystemsGroup/
├── Core/
│   ├── Inc/
│   ├── Src/
│   │   ├── main.c
│   │   ├── spi.c
│   │   ├── dma.c
│   │   ├── gpio.c
│   │   ├── w5500.c
│   │   └── wizchip_conf.c
│   └── Startup/
├── Drivers/
│   ├── CMSIS/
│   └── STM32F4xx_HAL_Driver/
├── Desktop/
│   ├── main.c
│   ├── gui.c
│   ├── gui.h
│   ├── ether.c
│   ├── ether.h
│   ├── ethertest.c
│   ├── protocol.c
│   ├── protocol.h
│   ├── network_identity.c
│   ├── network_identity.h
│   ├── runtime.c
│   ├── runtime.h
│   ├── PROTOCOL.md
│   └── Makefile
├── .cproject
├── .mxproject
├── .project
├── .gitignore
├── STM32F401RETX_FLASH.ld
├── STM32F401RETX_RAM.ld
├── theBetterSwitch.ioc
└── README.md
```

### Embedded Firmware

The embedded firmware is developed using STM32CubeIDE and STM32CubeMX.

The firmware uses the WIZnet W5500 library and associated examples for Ethernet packet transmission, reception, and device configuration.

STM32CubeMX and HAL are used to configure and manage SPI, interrupts, GPIO, and DMA transfers. DMA is utilized to improve data transfer efficiency.

#### Building the Firmware

1. Install STM32CubeIDE.
2. Import the repository as an existing STM32CubeIDE project.
3. Connect the NUCLEO-F401RE using USB.
4. Build the firmware.
5. Flash the firmware onto the microcontroller.

The `theBetterSwitch.ioc` file contains the STM32CubeMX hardware configuration.

### Desktop Application

#### Prerequisites

- GCC or Clang
- GTK 4
- pkg-config
- Make
- Platform-compatible packet capture dependencies

#### macOS

```bash
brew install gtk4 pkg-config
```

#### Ubuntu/Linux

```bash
sudo apt update
sudo apt install libgtk-4-dev build-essential pkg-config libpcap-dev
```

#### Windows

Native Windows development requires GTK 4, an appropriate C compiler, and Npcap with its development SDK.

WSL 2 may alternatively be used for GUI development and testing. Access to physical Ethernet interfaces for raw packet communication must be verified separately.

#### Building the Desktop Application

From the repository root:

```bash
cd Desktop
make
```

#### Test Mode

```bash
./messenger --test
```

Test mode allows the graphical interface to be evaluated without connecting to the STM32 or Ethernet hardware.

The application includes simulated remote computers that can be connected and disconnected through the test controls.

#### Hardware Mode

The desktop application is intended to communicate with the STM32 using raw Ethernet frames.

Consult `Desktop/PROTOCOL.md` and the application source code for the current communication protocol and runtime configuration.

Raw Ethernet communication may require elevated permissions or additional operating system configuration.

### Hardware Setup

1. Connect the three W5500 Ethernet modules to the STM32 using the SPI and GPIO configuration defined by the firmware.
2. Verify the wiring against the STM32CubeMX configuration.
3. Connect each computer to its corresponding Ethernet module.
4. Configure the W5500 modules for MACRAW operation as required by the firmware.
5. Flash and start the STM32 firmware.
6. Launch the desktop applications.

### Project Objectives

- Implement SPI communication between a microcontroller and multiple Ethernet modules.
- Utilize DMA for efficient peripheral communication.
- Develop a MAC-address-based Ethernet forwarding system.
- Implement automatic device discovery.
- Enable bidirectional communication between three computers.
- Support dynamic device connection management.
- Develop a graphical messaging interface.
- Implement file transfers between connected computers.
- Evaluate throughput, reliability, and system limitations.

### Demonstration

Firmware demonstration videos and photographs:

https://drive.google.com/drive/folders/1C4k3YYTx9TcNdILCEKM58DEAfBN5y_Kh

### External Resources

- GTK: https://www.gtk.org/
