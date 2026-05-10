# Dogtrack Firmware

This directory contains the source code for the Dogtrack ecosystem's embedded components, targeting the **ESP32-S3** (Collar) and **ESP32-C6** (Terminal).

## 🚀 Key Features

- **Service-Oriented Architecture**: Modular design with independent tasks for LoRa, GPS, IMU, and State detection.
- **Advanced Sensor Fusion**: Madgwick AHRS implementation for accurate 3D orientation tracking.
- **Reliable LoRa Link**: Custom MAC layer on top of E220-400T30D modules with ACKs and priority queues.
- **Low Power Optimization**: Utilizes LoRa WOR (Wake-on-Radio) for extended battery life.
- **Diagnostic Tools**: Built-in "GPS Bridge Mode" for direct u-blox configuration.

## 🏗️ Hardware Targets

| Feature | Collar (S3) | Terminal (C6) |
| :--- | :--- | :--- |
| **SoC** | ESP32-S3 | ESP32-C6 |
| **LoRa** | E220-400T30D | E220-400T30D |
| **Sensors** | GPS, IMU (9-axis) | - |
| **Comm** | LoRa (TX/RX) | LoRa + BLE |
| **LED** | RGB (WS2812) | RGB (WS2812) |

## 🛠️ Build & Flash Instructions

The project uses **PlatformIO** with the **ESP-IDF** framework.

### Environments
Defined in `platformio.ini`:
- `env:collar`: Compiles the Collar firmware (defines `BOARD_TYPE_COLLAR`).
- `env:terminal`: Compiles the Terminal firmware (defines `BOARD_TYPE_TERMINAL`).

### Commands
```bash
# Build & Upload Collar
pio run -e collar -t upload

# Build & Upload Terminal
pio run -e terminal -t upload

# Monitor Serial Output
pio device monitor
```

## 📂 Internal Services (`/lib`)

The firmware is built on several core services:

1.  **`lora_service`**: Manages the E220 module, packet serialization, and reliability.
2.  **`ble_service`**: (Terminal only) Implements NimBLE services for mobile app communication.
3.  **`dog_state_service`**: (Collar only) Analyzes sensor data to classify dog behavior.
4.  **`gps_service`**: High-performance u-blox UBX binary protocol parser.
5.  **`imu_service`**: Manages I2C IMU sensors and runs the Madgwick filter.
6.  **`telemetry_service`**: Handles periodic reporting jobs.

## 📡 LoRa Protocol Details

The wire format consists of a 5-byte header:
`Magic (0xCA)` | `Type (1B)` | `Seq (2B)` | `Flags (1B)`

### Priority Levels
| Level | Name | Use Case |
| :--- | :--- | :--- |
| 0 | `PRI_IMMEDIATE` | ACKs, Emergency Pings |
| 1 | `PRI_CRITICAL` | Alarms (Inverted, Low Battery) |
| 2 | `PRI_HIGH` | Real-time GPS/Tracking |
| 3 | `PRI_NORMAL` | Periodic Status Updates |
| 4 | `PRI_LOW` | Debug/Logs |

## 🛠️ Specialized Modes

### GPS Bridge Mode
In `src/collar/main.c`, uncomment `#define GPS_BRIDGE_MODE` to enable.
- **Function**: Forwards all traffic between USB-Serial (UART0) and the GPS module.
- **Use Case**: Allows using u-blox u-center software to configure or diagnose the GPS module directly.

## 📜 Development Notes

- **Pin Mapping**: See `include/pins.h` for centralized hardware definitions.
- **State Persistence**: Uses NVS (Non-Volatile Storage) for IMU calibration and sequence numbers.
- **RMT Driver**: Uses ESP-IDF 5.x RMT driver for WS2812 control; ensure custom RMT Copy Encoder is used.
