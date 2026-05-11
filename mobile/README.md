# Dogtrack Mobile

A Flutter-based mobile application designed for real-time dog tracking. This app acts as a handheld interface, communicating with the **Dogtrack Terminal** (ESP32-C6) over Bluetooth Low Energy (BLE). The terminal, in turn, receives long-range tracking data from **Dogtrack Collars** via LoRa.

## 🚀 Key Features

-   **Real-time Tracking:** Map-based visualization of user and dog positions.
-   **Radar Visualization:** Relative bearing and distance indicator (Radar Widget) that accounts for phone orientation (compass).
-   **Advanced Offline Maps:** Full offline support using `flutter_map_tile_caching` (v10) with regional management.
-   **Telemetry Monitoring:** Detailed system status including Battery (VBat), RSSI, SNR, RTT, and Motion State.
-   **Simulation Mode:** Built-in mock data generator for testing without physical hardware.
-   **System Logs:** Real-time log viewer for debugging BLE communication.

## 🏗️ Architecture

The project follows a controller-service pattern with `Provider` for state management:

-   **Controllers (`lib/controllers/`)**:
    -   `BluetoothController`: Manages BLE scanning, connection, and packet routing.
    -   `LocationController`: Handles phone GPS and compass (orientation) data.
    -   `MapRegionController`: Manages offline map tile stores and download progress.
-   **Services (`lib/services/`)**:
    -   `PacketParser`: Decodes custom binary protocol packets.
    -   `OfflineMapService`: Platform-abstracted (Mobile/Web) interface for FMTC.
    -   `MapTileManagerService`: Centralized tile layer configuration.
-   **Models (`lib/models/`)**:
    -   `LoraPacket`: Defines the binary protocol structure, types, and priorities.
    -   `OfflineRegion`: Data structure for persisted map areas.

## 📡 Communication Protocol (BLE)

The application communicates with the Dogtrack Terminal using a custom binary protocol.

### BLE Configuration
-   **Service UUID:** `d0612ace-0000-1000-8000-00805f9b34fb`
-   **Notify Char (ESP -> App):** `d0612ace-0001-...`
-   **Write Char (App -> ESP):** `d0612ace-0002-...`

### Packet Structure
Packets consist of a **Header** (5 bytes) followed by a **Payload**.

| Field | Size | Description |
| :--- | :--- | :--- |
| Type | 1 byte | `PacketType` enum (e.g., 0x10 for GpsFull) |
| Sequence | 2 bytes | Incremental packet ID (Little Endian) |
| Flags | 1 byte | Bitmask (e.g., 0x01 for Ack Required) |
| RSSI | 1 byte | Received Signal Strength at the gateway |

### Supported Packet Types
-   **0x10 (GpsFull):** Latitude, Longitude, Altitude, Speed, Heading, Sats, HDOP.
-   **0x20 (MotionState):** Unknown, Stationary, Walking, Running, Pointing (Ferma).
-   **0x30 (PowerStatus):** Battery voltage (VBat) in millivolts.
-   **0x40 (RfStatus):** LoRa link quality (RSSI, SNR, Retry Count).
-   **0x50 (SysStatus):** Uptime, Temperature, Reset Reason.
-   **0x01/0x02 (Ping/Pong):** Connectivity check and RTT calculation.

## 🗺️ Offline Mapping

The app uses `flutter_map_tile_caching` (v10) with an `ObjectBox` backend for high-performance tile storage.

-   **Store Management:** Users can define and download specific geographic regions.
-   **Metadata:** Bounds (SouthWest/NorthEast) are stored within FMTC store metadata for UI persistence.
-   **Multi-Store Support:** The map layer can pull tiles from multiple offline stores simultaneously.

## 🛠️ Development

### Prerequisites
-   Flutter SDK (^3.11.0)
-   `flutter_blue_plus` for BLE (Requires Android API 21+ / iOS 11+)
-   Permissions: Bluetooth (Scan/Connect) and Fine Location.

### Key Commands
- **Install Dependencies:** `flutter pub get`
- **Run the App:** `flutter run`
- **Run Tests:** `flutter test`

### Simulation Mode
To test without a device, use `BluetoothController.connectToMockDevice()`. This generates realistic movement and telemetry data centered around Ankara, Turkey (by default).

### Terminology
-   **Ferma (Pointing):** A specific dog state where it stands still upon finding prey.
-   **RTT (Round Trip Time):** Measures latency between the app and the ESP32-C6 terminal.
-   **VBat:** Battery voltage, typically ranging from 3.3V (empty) to 4.2V (full).

## 🧪 Testing
-   `test/packet_test.dart`: Validates binary serialization/deserialization.
-   `test/widget_test.dart`: Basic UI smoke tests.
