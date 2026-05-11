# Dogtrack BLE Communication Protocol (Terminal ↔ App)

This document specifies the Bluetooth Low Energy (BLE) protocol used for communication between the **Terminal (Gateway)** and the **Mobile Application**.

## Service Architecture

The Terminal acts as a BLE Peripheral, exposing a primary service for data exchange.

- **Service UUID**: `d0612ace-0000-1000-8000-00805f9b34fb`
- **Device Name**: `ESP32-Dogtrack` (default, configurable)

### Characteristics

| Characteristic | UUID | Properties | Description |
| :--- | :--- | :--- | :--- |
| **Telemetry (Notify)** | `d0612ace-0001-1000-8000-00805f9b34fb` | Notify | Terminal sends LoRa packets and system status to the App. |
| **Command (Write)** | `d0612ace-0002-1000-8000-00805f9b34fb` | Write | App sends commands (Ping, Config) to the Terminal. |

---

## Telemetry Format (Notify)

Data sent from the Terminal to the App via the Notify characteristic follows a 5-byte header format that encapsulates LoRa packets.

### Bridge Packet Structure
| Offset | Field | Type | Description |
| :--- | :--- | :--- | :--- |
| 0 | `type` | `uint8` | [Packet Type](LORA_PROTOCOL.md#packet-types). |
| 1-2 | `seq` | `uint16` | Sequence number (Little-Endian). |
| 3 | `flags` | `uint8` | [Control Flags](LORA_PROTOCOL.md#control-flags). |
| 4 | `rssi` | `int8` | RSSI of the LoRa packet as received by the Terminal. |
| 5-N | `payload` | `uint8[]` | Raw binary payload (See [Payload Definitions](LORA_PROTOCOL.md#payload-definitions)). |

---

## Command Format (Write)

Commands sent from the App to the Terminal (Write/WriteNoRsp) use an **Internal Descriptor** format. This allows the App to specify metadata for the Terminal's LoRa queuing system.

### Command Packet Structure
| Offset | Field | Type | Description |
| :--- | :--- | :--- | :--- |
| 0 | `type` | `uint8` | [Packet Type](LORA_PROTOCOL.md#packet-types). |
| 1 | `priority`| `uint8` | [Internal Priority](LORA_PROTOCOL.md#priority--queuing). |
| 2-5 | `timestamp`| `uint32` | Unix timestamp (UTC) at time of creation. |
| 6 | `mergeable`| `uint8` | 0: No, 1: Yes (LoRa frame packing). |
| 7 | `flags` | `uint8` | [Control Flags](LORA_PROTOCOL.md#control-flags) for LoRa header. |
| 8 | `len` | `uint8` | Payload length. |
| 9-N | `payload` | `uint8[]` | Optional payload for the command. |

### Common Commands
- **Ping (0x01)**: App checks if the Terminal is alive and calculates RTT.
- **LoRa Config (0xXX)**: (Reserved) App updates LoRa frequency or encryption keys.

---

## Connection Parameters

To ensure low latency and reliable data flow for real-time tracking:

- **MTU Size**: Optimized for 223 bytes (Requested by App).
- **Connection Interval**:
    - Minimum: 30ms (24 units)
    - Maximum: 50ms (40 units)
- **Supervision Timeout**: 4 seconds (400 units)
- **PHY**: Preferred 1M PHY.

---

## Mobile Implementation Details

The Flutter application uses the `flutter_blue_plus` library to manage this protocol.

1.  **Scanning**: Filters for the Service UUID `d0612ace`.
2.  **Service Discovery**: Identifies the Telemetry (Notify) and Command (Write) characteristics.
3.  **Notifications**: Enables notifications on the Telemetry characteristic to receive real-time updates.
4.  **Parsing**: Uses a zero-copy binary parser to map incoming bytes directly to domain models.
