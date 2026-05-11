# Dogtrack LoRa Communication Protocol

This document specifies the unified binary protocol used for long-range communication between the **Collar** and **Terminal**.

## Protocol Overview

The protocol is designed for high air-time efficiency, prioritizing critical behavior events and low-bandwidth telemetry.

- **Magic Byte**: `0xCA` (All valid frames must start with this).
- **Endianness**: Little-Endian (LE) for all multi-byte fields.
- **Alignment**: Packed (1-byte alignment).

---

## Frame Structure (Wire Format)

Each LoRa frame consists of a header followed by a variable-length payload.

### Header (5 Bytes)
| Offset | Field | Type | Description |
| :--- | :--- | :--- | :--- |
| 0 | `magic` | `uint8` | Always `0xCA`. |
| 1 | `type` | `uint8` | [Packet Type](#packet-types). |
| 2-3 | `seq` | `uint16` | Sequence number for tracking and ACKs. |
| 4 | `flags` | `uint8` | [Control Flags](#control-flags). |

### Control Flags
- `0x01`: **ACK Required** (Sender expects a confirmation).
- `0x02`: **Rejected** (Sent if a packet cannot be processed).
- `0x04`: **Has Next** (Indicates more packets are queued for immediate delivery).

---

## Packet Types

| Hex | Name | Priority | Description |
| :--- | :--- | :--- | :--- |
| **0x01** | `PKT_PING` | Normal | Keep-alive check with timestamp. |
| **0x02** | `PKT_PONG` | Normal | Response to Ping with processing latency. |
| **0x03** | `PKT_ACK` | Immediate | Acknowledgment for a specific `seq`. |
| **0x04** | `PKT_DEBUG`| Low | Null-terminated debug string. |
| **0x05** | `PKT_ERROR`| Critical | System error codes. |
| **0x10** | `PKT_GPS_FULL`| High | Complete GNSS data update. |
| **0x11** | `PKT_GPS_PART`| Normal | Partial/Differential GNSS update. |
| **0x12** | `PKT_GPS_EVT` | High | GNSS status changes (Fix Lost/OK). |
| **0x20** | `PKT_MOTION` | Critical | Behavior state (Pointing, Running, etc). |
| **0x21** | `PKT_IMU_EVT` | Immediate | Critical IMU events (Tilted, Inverted). |
| **0x30** | `PKT_PWR_STAT`| Normal | Battery voltage telemetry. |
| **0x31** | `PKT_PWR_EVT` | High | Power events (Battery Low/Critical). |
| **0x40** | `PKT_RF_STAT` | Low | Link quality metrics (RSSI, SNR). |
| **0x50** | `PKT_SYS_STAT`| Low | Uptime, Temperature, and Reset Reason. |

---

## Payload Definitions

### 0x01: `PKT_PING` (4 Bytes)
| Offset | Field | Type | Description |
| :--- | :--- | :--- | :--- |
| 0-3 | `timestamp`| `uint32` | Sender's uptime or UTC timestamp. |

### 0x02: `PKT_PONG` (6 Bytes)
| Offset | Field | Type | Description |
| :--- | :--- | :--- | :--- |
| 0-3 | `timestamp`| `uint32` | Mirrored timestamp from Ping. |
| 4-5 | `process_ms`| `uint16` | Time taken to respond in milliseconds. |

### 0x03: `PKT_ACK` (3 Bytes)
| Offset | Field | Type | Description |
| :--- | :--- | :--- | :--- |
| 0-1 | `seq` | `uint16` | Sequence number being acknowledged. |
| 2 | `rssi_seen` | `int8` | RSSI of the original packet as seen by receiver. |

### 0x10: `PKT_GPS_FULL` (18 Bytes)
| Offset | Field | Type | Scale / Unit |
| :--- | :--- | :--- | :--- |
| 0-3 | `lat` | `int32` | Degrees * 1e7 |
| 4-7 | `lon` | `int32` | Degrees * 1e7 |
| 8-11 | `alt` | `int32` | Meters * 100 |
| 12-13 | `speed` | `uint16` | m/s * 100 |
| 14-15 | `heading` | `uint16` | Degrees (0-359) |
| 16 | `sats` | `uint8` | Satellite count |
| 17 | `hdop` | `uint8` | Horizontal Dilution * 10 |

### 0x11: `PKT_GPS_PART` (20 Bytes)
| Offset | Field | Type | Description / Scale |
| :--- | :--- | :--- | :--- |
| 0 | `mask` | `uint8` | Bitmask of valid fields (GPS_F_XXX). |
| 1-4 | `lat` | `int32` | Degrees * 1e7 |
| 5-8 | `lon` | `int32` | Degrees * 1e7 |
| 9-12 | `alt | `int32` | Meters * 100 |
| 13-14 | `speed` | `uint16` | m/s * 100 |
| 15-16 | `heading` | `uint16` | Degrees (0-359) |
| 17 | `sats` | `uint8` | Satellite count |
| 18 | `fix_type` | `uint8` | 0: No Fix, 2: 2D, 3: 3D, etc. |
| 19 | `hdop` | `uint8` | Horizontal Dilution * 10 |

### 0x12: `PKT_GPS_EVT` (2 Bytes)
| Offset | Field | Type | Description |
| :--- | :--- | :--- | :--- |
| 0 | `event` | `uint8` | 1: FIX_LOST, 2: FIX_OK, 3: FIX_CHANGE. |
| 1 | `fix_type` | `uint8` | Current fix status. |

### 0x20: `PKT_MOTION_STATE` (1 Byte)
| Offset | Field | Type | Description |
| :--- | :--- | :--- | :--- |
| 0 | `state` | `uint8` | 0: Stopped, 1: Walking, 2: Running, 3: Pointing (Ferma). |

### 0x21: `PKT_IMU_EVT` (1 Byte)
| Offset | Field | Type | Description |
| :--- | :--- | :--- | :--- |
| 0 | `event` | `uint8` | 1: TILTED, 2: INVERTED. |

### 0x30: `PKT_PWR_STAT` (2 Bytes)
| Offset | Field | Type | Unit |
| :--- | :--- | :--- | :--- |
| 0-1 | `vbat` | `uint16` | Battery voltage in millivolts (mV). |

### 0x31: `PKT_PWR_EVT (3 Bytes)
| Offset | Field | Type | Description |
| :--- | :--- | :--- | :--- |
| 0 | `event` | `uint8` | 1: LOW, 2: CRITICAL. |
| 1-2 | `vbat` | `uint16` | Battery voltage in mV. |

### 0x40: `PKT_RF_STAT` (4 Bytes)
| Offset | Field | Type | Description |
| :--- | :--- | :--- | :--- |
| 0 | `rssi` | `int8` | Signal strength (dBm). |
| 1 | `snr` | `int8` | Signal-to-noise ratio. |
| 2-3 | `retry_count`| `uint16` | Cumulative LoRa transmission retries. |

### 0x50: `PKT_SYS_STAT` (6 Bytes)
| Offset | Field | Type | Description |
| :--- | :--- | :--- | :--- |
| 0-3 | `uptime_s` | `uint32` | System uptime in seconds. |
| 4 | `temp_c` | `int8` | MCU Temperature in Celsius. |
| 5 | `reset_reason`| `uint8` | ESP-IDF reset reason code. |

---

## Priority & Queuing

Packets are handled based on their `packet_priority_t` level:

1.  **IMMEDIATE** (0): Bypasses the main queue. Sent within the next available LoRa slot.
2.  **CRITICAL** (1): High importance events.
3.  **HIGH** (2): Tracking data.
4.  **NORMAL** (3): Standard status updates.
5.  **LOW** (4): Debug and non-essential telemetry.

---

## E220-400T30D Hardware Config

- **Baud Rate**: 115200 bps
- **Air Data Rate**: 2.4kbps (Optimized for range)
- **Bandwidth**: 433MHz
- **TX Power**: 30dBm (1 Watt)
- **Transmission Mode**: Fixed Transmission (Point-to-Point)
