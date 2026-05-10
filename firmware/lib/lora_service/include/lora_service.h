#pragma once

#include "lora_protocol.h"
#include "lora_e220.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

typedef void (*lora_callback_t)(packet_header_t *header, uint8_t *payload, size_t len, int8_t rssi, int64_t receive_us);

/**
 * @brief Structure for tracking packets waiting for ACK
 */
typedef struct {
    packet_descriptor_t descriptor;
    packet_header_t wire_header;
    int64_t last_sent_us;
    uint8_t retries;
    bool active;
} ack_pending_packet_t;

typedef struct {
    lora_e220_t driver;
    e220_module_info_t info;
    e220_configuration_t cfg;
    QueueHandle_t queues[PRI_COUNT];
    uint32_t queue_drops[PRI_COUNT];
    lora_callback_t callback;
    uint16_t next_seq;

    QueueHandle_t rx_packet_queue;
    uint32_t rx_queue_drops;
    
    ack_pending_packet_t pending_acks[MAX_PENDING_ACKS];
    uint16_t rx_window_base;
    uint32_t rx_window_mask;
    
    SemaphoreHandle_t mutex;
    SemaphoreHandle_t radio_mutex;

    TaskHandle_t tx_task_handle;
    TaskHandle_t rx_task_handle;
    TaskHandle_t proto_task_handle;
    bool is_running;
} lora_service_t;

typedef struct {
    uart_port_t uart;
    int tx_pin;
    int rx_pin;
    int aux_pin;
    int m0_pin;
    int m1_pin;
    lora_callback_t on_data_received;
    bool enable_rssi;
    lora_mode_t tx_mode;
    lora_mode_t rx_mode;
} lora_service_config_t;

esp_err_t lora_service_init(lora_service_t *service, const lora_service_config_t *config);

/**
 * @brief Push a packet to the priority queues using a descriptor
 */
esp_err_t lora_service_send_packet(lora_service_t *service, const packet_descriptor_t *descriptor);

void lora_service_print_module_info(lora_service_t *service);
esp_err_t lora_service_set_mode(lora_service_t *service, lora_mode_t mode);
