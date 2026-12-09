# Dogtrack Hardware

This directory contains hardware-related information, pinouts, and technical datasheets for the Dogtrack ecosystem.

## 🛠️ Components List (BOM)

### Collar (ESP32-S3)
- **MCU**: ESP32-S3 Super Mini.
- **GNSS**: u-blox NEO-M8N (supports GPS, Galileo, GLONASS).
- **LoRa**: Ebyte E220-400T30D (433MHz, 30dBm).
- **IMU**: HW-290 (MPU9250 9-Axis Gyro/Accel/Mag).
- **LED**: WS2812B RGB LED.
- **Power**: 3.7V LiPo with charging circuit.

### Terminal (ESP32-C6)
- **MCU**: ESP32-C6-DevKitC-1.
- **LoRa**: Ebyte E220-400T30D (433MHz, 30dBm).
- **LED**: Onboard WS2812B.

---

## 📍 Pin Mapping

### Collar (ESP32-S3)
| Component | Function | GPIO |
| :--- | :--- | :--- |
| **LoRa** | TX / RX | 17 / 18 |
| **LoRa** | AUX / M0 / M1 | 34 / 33 / 21 |
| **GPS** | TX / RX | 4 / 5 |
| **I2C** | SDA / SCL | 1 / 2 |
| **LED** | Data | 48 |
| **IMU** | FSYNC / INTA / DRDY | 40 / 41 / 42 |
| **Buzzer** | Signal | 3 |

### Terminal (ESP32-C6)
| Component | Function | GPIO |
| :--- | :--- | :--- |
| **LoRa** | TX / RX | 4 / 5 |
| **LoRa** | AUX | 3 |
| **LED** | Data | 8 |

---

## 📡 Peripheral Configuration

### I2C Bus (Collar)
- **Speed**: 400kHz (Fast Mode).
- **Address Map**:
  - ADXL345: `0x53`
  - ITG3205: `0x68`
  - HMC5883L: `0x1E`

### UART Ports
- **LoRa**: 115200 bps (Default).
- **GPS**: 9600 bps (Standard) / up to 115200 bps (Configured).

---

## 📚 Datasheets Index

Technical documentation extracted from component datasheets can be found in:
- [**E220-400T30D (LoRa)**](datasheet-txt/e220-400t30d_datasheet.txt)
- [**u-blox NEO-M8 (GPS)**](datasheet-txt/neo-m8_datasheet.txt)
- [**ADXL345 (Accel)**](datasheet-txt/adxl345_datasheet.txt)
- [**HMC5883L (Mag)**](datasheet-txt/hmc5883l_datasheet.txt)
- [**ITG-3205 (Gyro)**](datasheet-txt/itg-3205_datasheet.txt)
