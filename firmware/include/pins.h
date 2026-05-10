#pragma once

#include "driver/gpio.h"
#include "driver/uart.h"

/* 
 * Bu dosya projedeki tüm donanım pinlerini merkezi olarak yönetir.
 * Karta özel pin tanımlamaları BOARD_TYPE_X bayraklarına göre yapılır.
 */

#ifdef BOARD_TYPE_COLLAR
    /* --- ESP32-S3 DevKitM-1 (Collar) Pin Tanımlamaları --- */
    
    // LoRa E220 UART & Control
    #define LORA_UART_PORT      UART_NUM_1
    #define LORA_TX_PIN         GPIO_NUM_17
    #define LORA_RX_PIN         GPIO_NUM_18
    #define LORA_AUX_PIN        GPIO_NUM_19
    #define LORA_M0_PIN         GPIO_NUM_20
    #define LORA_M1_PIN         GPIO_NUM_21

    // GPS UART
    #define GPS_UART_PORT       UART_NUM_2
    #define GPS_TX_PIN          GPIO_NUM_4
    #define GPS_RX_PIN          GPIO_NUM_5
    #define GPS_PPS_PIN         GPIO_NUM_6

    // I2C (IMU - Accelerometer, Gyro, Compass)
    #define I2C_PORT            I2C_NUM_0
    #define I2C_SDA_PIN         GPIO_NUM_1
    #define I2C_SCL_PIN         GPIO_NUM_2

    #define IMU_MAG_DRDY        GPIO_NUM_42
    #define IMU_ACCEL_INT       GPIO_NUM_41
    #define IMU_GYRO_INT        GPIO_NUM_40

    // Battery Voltage
    #define VOLTAGE_READ_PIN    GPIO_NUM_15
    #define VOLTAGE_CTRL_PIN    GPIO_NUM_16

    // RGB LED
    #define RGB_LED_PIN         GPIO_NUM_48

#elif defined(BOARD_TYPE_TERMINAL)
    /* --- ESP32-C6 DevKitC-1 (Terminal) Pin Tanımlamaları --- */
    
    // LoRa E220 UART & Control
    #define LORA_UART_PORT      UART_NUM_1
    #define LORA_TX_PIN         GPIO_NUM_4
    #define LORA_RX_PIN         GPIO_NUM_5
    #define LORA_AUX_PIN        GPIO_NUM_3
    #define LORA_M0_PIN         GPIO_NUM_10
    #define LORA_M1_PIN         GPIO_NUM_11

    // RGB LED
    #define RGB_LED_PIN         GPIO_NUM_8

#else
    #error "Lütfen platformio.ini dosyasında BOARD_TYPE_COLLAR veya BOARD_TYPE_TERMINAL tanımlayın!"
#endif
