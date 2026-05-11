# 🐕 Dogtrack: Professional Hunting & Tracking Ecosystem

**Dogtrack** is a high-performance, long-range IoT ecosystem designed for real-time tracking of hunting dogs. It features advanced behavior detection (Ferma/Pointing), long-range LoRa communication, and a polished mobile interface with offline map support.

---

## 🏗️ System Architecture

The ecosystem consists of three interconnected layers:

1.  **Collar (Mobile Node)**:
    *   **Core**: ESP32-S3.
    *   **Sensors**: u-blox NEO-M8 (GPS), ADXL345 (Accel), ITG3205 (Gyro), HMC5883L (Mag).
    *   **Logic**: Sensor fusion and a temporal behavior state machine.
    *   **Comm**: LoRa (433MHz) via E220-400T30D.
2.  **Terminal (Gateway Node)**:
    *   **Core**: ESP32-C6.
    *   **Role**: Bridges long-range LoRa packets to the mobile application via BLE.
    *   **Comm**: LoRa (Node Link) + NimBLE (App Link).
3.  **Mobile Application**:
    *   **Framework**: Flutter.
    *   **Features**: Real-time radar/map tracking, offline tile management, and telemetry visualization.

---

## 📂 Project Structure

```text
dogtrack/
├── firmware/           # ESP-IDF / PlatformIO Project
│   ├── lib/            # Core Services (LoRa, BLE, GPS, IMU, etc.)
│   ├── src/collar/     # Collar-specific logic
│   └── src/terminal/   # Terminal-specific gateway logic
├── mobile/             # Flutter Mobile Application
│   ├── lib/            # State management, UI, and protocol parsing
│   └── test/           # Protocol and widget tests
└── hardware/           # Hardware design and documentation
    └── datasheet-txt/  # Extracted technical data for components
    └── datasheet-pdf/  # Datasheets for components
    └── pins-img/       # Pinout images for SoCs
    └── cad/            # CAD files
```

---

## 📡 Communication Protocols

Dogtrack uses a unified binary protocol designed for air-time efficiency and zero-copy BLE mapping.

Detailed specifications can be found in [**LORA_PROTOCOL.md**](LORA_PROTOCOL.md) and [**BLE_PROTOCOL.md**](BLE_PROTOCOL.md).

---

## 🔍 Key Features

-   **Ferma (Pointing) Detection**: Advanced variance analysis of IMU data to detect when a dog is "pointing" (standing still near prey).
-   **GPS Bridge Mode**: A built-in diagnostic mode in the Collar firmware to connect the u-blox module directly to PC software (u-center) via UART.
-   **Offline Maps**: High-performance tile caching for remote hunting areas where cellular signal is non-existent.
-   **Adaptive Telemetry**: Dynamic reporting intervals based on activity levels and system state.

---

## 📜 Documentation Index

- [**LoRa Communication Protocol**](LORA_PROTOCOL.md): Detailed binary packet structures and RF configuration.
- [**BLE Communication Protocol**](BLE_PROTOCOL.md): Terminal-to-App bridge format and GATT services.
- [**Firmware Documentation**](firmware/README.md): Detailed logic flows, service APIs, and build configurations.
- [**Mobile Documentation**](mobile/README.md): App architecture, BLE services, and simulation mode.
- [**Hardware Documentation**](hardware/README.md): Pinouts, component selection, and datasheets.

---
*Developed for professional hunters and dog trainers.*
