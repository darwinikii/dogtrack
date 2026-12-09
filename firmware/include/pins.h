#pragma once

#include "driver/gpio.h"
#include "driver/uart.h"

/* 
 * Bu dosya projedeki tüm donanım pinlerini merkezi olarak yönetir.
 * Karta özel pin tanımlamaları BOARD_TYPE_X bayraklarına göre yapılır.
 */

#ifdef BOARD_TYPE_COLLAR
    /* --- ESP32-S3 Super Mini (Collar) Pin Tanımlamaları --- */
    
    // LoRa E220 UART & Control
    #define LORA_UART_PORT      UART_NUM_1
    #define LORA_TX_PIN         GPIO_NUM_17
    #define LORA_RX_PIN         GPIO_NUM_18
    #define LORA_AUX_PIN        GPIO_NUM_34
    #define LORA_M0_PIN         GPIO_NUM_33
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

    #define IMU_FSYNC           GPIO_NUM_39
    #define IMU_INTA            GPIO_NUM_41
    #define IMU_DRDY            GPIO_NUM_45

    // Battery Voltage & Power Control (CD4027 Flip-Flop)
    #define VOLTAGE_READ_PIN    GPIO_NUM_7
    #define CD4027_SET_PIN      GPIO_NUM_15
    #define CD4027_RESET_PIN    GPIO_NUM_16

    // RGB LED
    #define RGB_LED_PIN         GPIO_NUM_48

    // Passive Buzzer
    #define BUZZER_PIN          GPIO_NUM_3

#elif defined(BOARD_TYPE_TERMINAL)
    /* --- ESP32-S3 DevKitC-1 (Terminal) Pin Tanımlamaları --- */
    
    // LoRa E220 UART & Control
    #define LORA_UART_PORT      UART_NUM_1
    #define LORA_TX_PIN         GPIO_NUM_4
    #define LORA_RX_PIN         GPIO_NUM_5
    #define LORA_AUX_PIN        GPIO_NUM_3
    #define LORA_M0_PIN         GPIO_NUM_10
    #define LORA_M1_PIN         GPIO_NUM_11

    // RGB LED
    #define RGB_LED_PIN         GPIO_NUM_47

#else
    #error "Lütfen platformio.ini dosyasında BOARD_TYPE_COLLAR veya BOARD_TYPE_TERMINAL tanımlayın!"
#endif
