# Dogtrack Firmware Libraries

This directory contains the core services and drivers used by the Dogtrack firmware. These libraries are designed to be modular and reusable across the Collar and Terminal targets.

## 📦 Core Services

### 1. `lora_service`
The heart of the long-range communication link.
- **Features**: Packet serialization, priority queuing, ACK management, and E220 hardware control.
- **Key Files**: `lora_protocol.h` (protocol definition), `lora_service.c` (logic).

### 2. `ble_service` (Terminal Only)
Handles communication with the mobile application.
- **Stack**: NimBLE (low memory overhead).
- **GATT Service**: Custom service for bidirectional packet transfer.
- **Mapping**: Maps LoRa packet fields into BLE notifications using a 5-byte header (Type, Seq, Flags, RSSI) for efficiency.

### 3. `dog_state_service` (Collar Only)
Classifies dog behavior in real-time.
- **States**: Stopped, Walking, Running, Pointing (Ferma).
- **Logic**: Uses variance analysis of IMU data and GPS speed with temporal confirmation windows to prevent state flickering.

### 4. `gps_service`
Interfaces with the u-blox GNSS module.
- **Protocol**: u-blox UBX (Binary) for high efficiency.
- **Features**: Fix status tracking, system time synchronization, and diagnostic reporting.

### 5. `imu_service`
Manages the 9-axis sensor array.
- **Sensors**: ADXL345, ITG3205, HMC5883L.
- **Fusion**: Runs the **Madgwick AHRS** filter to produce Roll, Pitch, and Yaw.
- **Calibration**: Supports loading/saving calibration offsets to NVS.

### 6. `telemetry_service`
A scheduler for periodic tasks.
- **Function**: Executes "jobs" (like sending GPS updates or system status) at defined intervals.
- **Optimization**: Supports jittered intervals to prevent packet collisions.

---

## 🛠️ Usage in `app_main`

Services follow a standard lifecycle:
1. **Initialize**: `xxx_service_init(&service_handle, &config)`.
2. **Start**: `xxx_service_start_task(&service_handle)`.
3. **Data Access**: `xxx_service_get_data(&service_handle, &data_struct)`.

## 📜 Coding Conventions
- **Error Handling**: Every function returns `esp_err_t`. Use `ESP_ERROR_CHECK` during initialization.
- **Concurrency**: Services run in their own FreeRTOS tasks. Data sharing is handled via thread-safe getters or internal mutexes.
- **Logging**: Uses `ESP_LOG` with component-specific tags.
