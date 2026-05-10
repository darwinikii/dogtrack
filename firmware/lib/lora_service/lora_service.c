#include "lora_service.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_timer.h"
#include <string.h>

static const char *TAG = "LORA_SVC";

static bool is_duplicate(lora_service_t *service, uint16_t seq)
{
    if (service->rx_window_mask == 0)
    {
        service->rx_window_base = seq;
        service->rx_window_mask = 1;
        ESP_LOGI(TAG, "RX Window initialized: seq=%u", seq);
        return false;
    }

    int16_t diff = (int16_t)(seq - service->rx_window_base);

    if (diff < -32)
    {
        ESP_LOGW(TAG, "RX Packet too old: seq=%u (base=%u, diff=%d)", seq, service->rx_window_base, diff);
        return true;
    }

    if (diff >= 32 || diff < 0)
    {
        if (diff > 0)
        {
            ESP_LOGI(TAG, "RX Window Jump: %u -> %u (diff=%d)", service->rx_window_base, seq, diff);
            service->rx_window_base = seq;
            service->rx_window_mask = 1;
            return false;
        }
        else
        {
            ESP_LOGD(TAG, "RX Packet duplicate (historic): seq=%u (base=%u)", seq, service->rx_window_base);
            return true;
        }
    }

    uint32_t bit = 1UL << diff;
    if (service->rx_window_mask & bit)
    {
        ESP_LOGD(TAG, "RX Packet duplicate (mask): seq=%u", seq);
        return true;
    }

    service->rx_window_mask |= bit;

    while (service->rx_window_mask & 1)
    {
        service->rx_window_mask >>= 1;
        service->rx_window_base++;
    }

    return false;
}

static size_t get_payload_size_by_type(packet_type_t type)
{
    switch (type)
    {
    case PKT_ACK:
        return sizeof(pkt_ack_t);
    case PKT_PING:
        return sizeof(pkt_ping_t);
    case PKT_PONG:
        return sizeof(pkt_pong_t);
    case PKT_GPS_FULL:
        return sizeof(pkt_gps_full_t);
    case PKT_GPS_PART:
        return sizeof(pkt_gps_part_t);
    case PKT_GPS_EVENT:
        return sizeof(pkt_gps_event_t);
    case PKT_MOTION_STATE:
        return sizeof(pkt_motion_state_t);
    case PKT_IMU_EVENT:
        return sizeof(pkt_imu_event_t);
    case PKT_POWER_STATUS:
        return sizeof(pkt_power_status_t);
    case PKT_POWER_EVENT:
        return sizeof(pkt_power_event_t);
    case PKT_RF_STATUS:
        return sizeof(pkt_rf_status_t);
    case PKT_SYS_STATUS:
        return sizeof(pkt_sys_status_t);
    default:
        return 0;
    }
}

static uint16_t get_next_seq(lora_service_t *service)
{
    uint16_t seq;
    xSemaphoreTake(service->mutex, portMAX_DELAY);
    seq = service->next_seq++;
    xSemaphoreGive(service->mutex);
    return seq;
}

static bool add_pending_ack(lora_service_t *service, const packet_descriptor_t *pkt, uint16_t seq)
{
    packet_header_t header = {
        .magic = LORA_MAGIC_VALUE,
        .type = pkt->type,
        .flags = pkt->header_flags,
        .seq = seq};

    for (int i = 0; i < MAX_PENDING_ACKS; i++)
    {
        if (!service->pending_acks[i].active)
        {
            service->pending_acks[i].descriptor = *pkt;
            service->pending_acks[i].wire_header = header;
            service->pending_acks[i].last_sent_us = esp_timer_get_time();
            service->pending_acks[i].retries = 0;
            service->pending_acks[i].active = true;
            return true;
        }
    }

    ESP_LOGW(TAG, "Pending ACK list full!");
    return false;
}

static bool process_ack_retries(lora_service_t *service)
{
    int64_t now_us = esp_timer_get_time();
    bool activity = false;

    for (int i = 0; i < MAX_PENDING_ACKS; i++)
    {
        ack_pending_packet_t *ack = &service->pending_acks[i];

        if (!ack->active)
            continue;

        if ((now_us - ack->last_sent_us) < (int64_t)LORA_RETRY_INTERVAL_MS * 1000)
            continue;

        activity = true;

        if (ack->retries >= LORA_RETRY_COUNT)
        {
            ESP_LOGW(TAG, "ACK timeout seq=%d", ack->wire_header.seq);
            ack->active = false;
            continue;
        }

        ack->wire_header.flags &= ~FLAG_HAS_NEXT;

        ESP_LOGW(TAG, "ACK retry seq=%d", ack->wire_header.seq);

        uint8_t buffer[sizeof(packet_header_t) + MAX_PAYLOAD_SIZE];
        memcpy(buffer, &ack->wire_header, sizeof(packet_header_t));
        memcpy(buffer + sizeof(packet_header_t), ack->descriptor.payload, ack->descriptor.payload_len);
        size_t total_len = sizeof(packet_header_t) + ack->descriptor.payload_len;

        xSemaphoreTake(service->radio_mutex, portMAX_DELAY);
        esp_err_t err = lora_e220_send(&service->driver, buffer, total_len);
        xSemaphoreGive(service->radio_mutex);

        if (err != ESP_OK)
        {
            ESP_LOGE(TAG, "Retry TX failed: %s", esp_err_to_name(err));
        }

        ack->last_sent_us = esp_timer_get_time();
        ack->retries++;
    }

    return activity;
}

static bool build_frame(lora_service_t *service, packet_priority_t pri, lora_frame_t *out)
{
    out->packet_count = 0;
    out->payload_len = 0;
    out->mergeable = true;
    out->priority = pri;

    packet_descriptor_t desc;
    while (xQueuePeek(service->queues[pri], &desc, 0) == pdTRUE)
    {
        if ((!desc.mergeable && out->packet_count > 0) || !out->mergeable)
            break;

        size_t required = sizeof(packet_header_t) + desc.payload_len;
        if (out->payload_len + required > MAX_FRAME_PAYLOAD_SIZE)
            break;

        xQueueReceive(service->queues[pri], &desc, 0);

        packet_header_t wire_h = {
            .magic = LORA_MAGIC_VALUE,
            .type = desc.type,
            .flags = desc.header_flags};

        wire_h.seq = get_next_seq(service);

        packet_descriptor_t next_desc;
        if (xQueuePeek(service->queues[pri], &next_desc, 0) == pdTRUE)
        {
            size_t next_required = sizeof(packet_header_t) + next_desc.payload_len;
            if (next_desc.mergeable && (out->payload_len + required + next_required <= MAX_FRAME_PAYLOAD_SIZE))
            {
                wire_h.flags |= FLAG_HAS_NEXT;
            }
        }

        memcpy(out->payload + out->payload_len, &wire_h, sizeof(packet_header_t));
        out->payload_len += sizeof(packet_header_t);

        memcpy(out->payload + out->payload_len, desc.payload, desc.payload_len);
        out->payload_len += desc.payload_len;

        out->packet_count++;

        if (!desc.mergeable)
            out->mergeable = false;

        if (wire_h.flags & FLAG_ACK_REQUIRED)
        {
            add_pending_ack(service, &desc, wire_h.seq);
        }
    }

    return out->packet_count > 0;
}

static void lora_rx_task(void *pvParameters)
{
    lora_service_t *service = (lora_service_t *)pvParameters;

    uint8_t temp_buffer[512];
    size_t temp_len;

    static uint8_t stream_buffer[1024];
    size_t stream_len = 0;

    while (1)
    {
        if (lora_e220_receive(&service->driver, temp_buffer, sizeof(temp_buffer), &temp_len, 20) == ESP_OK && temp_len > 0)
        {
            if (stream_len + temp_len <= sizeof(stream_buffer))
            {
                memcpy(stream_buffer + stream_len, temp_buffer, temp_len);
                stream_len += temp_len;
            }
            else
            {
                size_t overflow = (stream_len + temp_len) - sizeof(stream_buffer);
                if (overflow >= stream_len)
                {
                    stream_len = 0;
                    memcpy(stream_buffer, temp_buffer, temp_len);
                    stream_len = temp_len;
                }
                else
                {
                    memmove(stream_buffer, stream_buffer + overflow, stream_len - overflow);
                    memcpy(stream_buffer + stream_len - overflow, temp_buffer, temp_len);
                    stream_len = sizeof(stream_buffer);
                }
                ESP_LOGW(TAG, "Stream buffer overflow handled, oldest data dropped");
            }
        }

        size_t offset = 0;

        while (offset < stream_len)
        {
            if (offset > 0 && offset % 256 == 0)
            {
                vTaskDelay(1);
            }

            if (stream_buffer[offset] != LORA_MAGIC_VALUE)
            {
                ESP_LOGI(TAG, "Unknown magic byte 0x%02X at offset %u, skipping", stream_buffer[offset], offset);
                offset++;
                continue;
            }

            if (offset + sizeof(packet_header_t) > stream_len)
                break;

            int64_t receive_us = esp_timer_get_time();

            packet_header_t *h = (packet_header_t *)&stream_buffer[offset];
            size_t p_size = get_payload_size_by_type((packet_type_t)h->type);

            if (p_size == 0 && (packet_type_t)h->type != PKT_NONE)
            {
                ESP_LOGI(TAG, "Unknown packet type 0x%02X at offset %u, skipping magic", h->type, offset);
                offset++;
                continue;
            }

            bool has_next = (h->flags & FLAG_HAS_NEXT);
            size_t expected = sizeof(packet_header_t) + p_size + (has_next ? 0 : 1);

            if (offset + expected > stream_len)
                break;

            rx_packet_t pkt;

            pkt.receive_us = receive_us;

            memcpy(&pkt.header, h, sizeof(packet_header_t));
            memcpy(pkt.payload, &stream_buffer[offset + sizeof(packet_header_t)], p_size);

            pkt.payload_len = p_size;

            if (!has_next)
                pkt.rssi = (int8_t)(stream_buffer[offset + sizeof(packet_header_t) + p_size] - 256);
            else
                pkt.rssi = 0;

            if (pkt.header.flags & FLAG_ACK_REQUIRED)
            {
                pkt_ack_t ack_payload = {
                    .seq = pkt.header.seq,
                    .rssi_seen = pkt.rssi};

                packet_descriptor_t desc = {
                    .type = PKT_ACK,
                    .priority = PRI_IMMEDIATE,
                    .payload_len = sizeof(pkt_ack_t),
                    .header_flags = FLAG_NONE,
                    .mergeable = false};

                memcpy(desc.payload, &ack_payload, sizeof(pkt_ack_t));
                lora_service_send_packet(service, &desc);
            }

            BaseType_t send_ok;
            int retries = 3;

            do
            {
                send_ok = xQueueSend(service->rx_packet_queue, &pkt, pdMS_TO_TICKS(5));
                if (send_ok == pdTRUE)
                    break;
            } while (--retries > 0);

            if (send_ok != pdTRUE)
            {
                service->rx_queue_drops++;
                ESP_LOGW(TAG, "RX Queue full, packet dropped! seq=%u", pkt.header.seq);
            }

            offset += expected;
        }

        if (offset > 0 && offset < stream_len)
        {
            memmove(stream_buffer, stream_buffer + offset, stream_len - offset);
            stream_len -= offset;
        }
        else if (offset >= stream_len)
        {
            stream_len = 0;
        }

        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

static void lora_protocol_task(void *pvParameters)
{
    lora_service_t *service = (lora_service_t *)pvParameters;
    rx_packet_t pkt;

    while (1)
    {
        if (xQueueReceive(service->rx_packet_queue, &pkt, portMAX_DELAY))
        {
            ESP_LOGI(TAG, "Proto RX: type=%d, seq=%u, len=%d, rssi=%d",
                     pkt.header.type, pkt.header.seq, pkt.payload_len, pkt.rssi);

            if (pkt.header.type == PKT_ACK)
            {
                pkt_ack_t *ack = (pkt_ack_t *)pkt.payload;

                for (int i = 0; i < MAX_PENDING_ACKS; i++)
                {
                    if (service->pending_acks[i].active &&
                        service->pending_acks[i].wire_header.seq == ack->seq)
                    {
                        service->pending_acks[i].active = false;
                        ESP_LOGI(TAG, "ACK confirmed for seq=%u", ack->seq);
                    }
                }

                continue;
            }

            if (is_duplicate(service, pkt.header.seq))
                continue;

            if (service->callback)
            {
                service->callback(&pkt.header, pkt.payload, pkt.payload_len, pkt.rssi, pkt.receive_us);
            }
        }
    }
}

static void lora_tx_task(void *pvParameters)
{
    lora_service_t *service = (lora_service_t *)pvParameters;
    lora_frame_t frame;

    while (1)
    {
        bool activity = false;

        if (process_ack_retries(service))
        {
            activity = true;
        }

        for (int p = PRI_IMMEDIATE; p < PRI_COUNT; p++)
        {
            if (build_frame(service, p, &frame))
            {
                activity = true;
                xSemaphoreTake(service->radio_mutex, portMAX_DELAY);

                esp_err_t err = lora_e220_send(&service->driver, frame.payload, frame.payload_len);
                xSemaphoreGive(service->radio_mutex);

                if (err == ESP_OK)
                {
                    ESP_LOGI(TAG, "LoRa Sent: packets=%d, pri=%d, len=%d",
                             frame.packet_count, p, frame.payload_len);
                }
                else
                {
                    ESP_LOGE(TAG, "LoRa TX failed: %s, pri=%d", esp_err_to_name(err), p);
                    service->queue_drops[p]++;
                }

                break;
            }
        }

        if (activity)
        {
            vTaskDelay(pdMS_TO_TICKS(5));
        }
        else
        {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
}

esp_err_t lora_service_init(lora_service_t *service, const lora_service_config_t *config)
{
    if (!service || !config)
        return ESP_ERR_INVALID_ARG;

    memset(service, 0, sizeof(lora_service_t));
    service->next_seq = 1;
    service->callback = config->on_data_received;

    ESP_LOGI(TAG, "Initializing LoRa Service...");

    service->mutex = xSemaphoreCreateMutex();
    if (service->mutex == NULL)
        return ESP_ERR_NO_MEM;

    service->radio_mutex = xSemaphoreCreateMutex();
    if (service->radio_mutex == NULL)
    {
        return ESP_ERR_NO_MEM;
    }

    for (int i = PRI_IMMEDIATE; i < PRI_COUNT; i++)
    {
        service->queues[i] = xQueueCreate(10, sizeof(packet_descriptor_t));
        if (service->queues[i] == NULL)
            return ESP_ERR_NO_MEM;
    }

    service->rx_packet_queue = xQueueCreate(20, sizeof(rx_packet_t));

    esp_err_t err = lora_e220_init(&service->driver, config->uart, config->tx_pin, config->rx_pin, config->aux_pin, config->m0_pin, config->m1_pin, config->tx_mode, config->rx_mode);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Failed to initialize E220 driver: %s", esp_err_to_name(err));
        return err;
    }

    int retries = 3;
    while (retries > 0)
    {
        err = lora_e220_get_module_info(&service->driver, &service->info);
        if (err == ESP_OK)
            break;
        retries--;
        if (retries > 0)
        {
            ESP_LOGW(TAG, "LoRa Module info not responding, retrying... (%d left)", retries);
            vTaskDelay(pdMS_TO_TICKS(500));
        }
    }

    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "LoRa Module not responding! Check wiring and pins. Error: %s", esp_err_to_name(err));
        return err;
    }

    if (lora_e220_get_configuration(&service->driver, &service->cfg) != ESP_OK)
    {
        ESP_LOGE(TAG, "Failed to get LoRa configuration");
        return ESP_FAIL;
    }

    bool cfg_changed = false;
    if (((service->cfg.reg3 >> 7) & 0x1) != (config->enable_rssi ? 1 : 0))
    {
        if (config->enable_rssi)
        {
            // 7. biti SET et (1 yap): OR operatörü kullanılır
            service->cfg.reg3 |= (1 << 7);
        }
        else
        {
            // 7. biti CLEAR et (0 yap): AND NOT operatörü kullanılır
            service->cfg.reg3 &= ~(1 << 7);
        }
        cfg_changed = true;
    }

    if (cfg_changed)
    {
        lora_e220_set_configuration(&service->driver, &service->cfg, true);
        ESP_LOGI(TAG, "LoRa Configuration updated and cached.");
    }

    service->is_running = true;

    if (xTaskCreate(lora_rx_task, "lora_rx", 4096, service, 8, &service->rx_task_handle) != pdPASS)
    {
        ESP_LOGE(TAG, "Failed to create lora_rx task");
        service->is_running = false;
        return ESP_FAIL;
    }

    if (xTaskCreate(lora_protocol_task, "lora_proto", 4096, service, 7, &service->proto_task_handle) != pdPASS)
    {
        ESP_LOGE(TAG, "Failed to create lora_proto task");
        service->is_running = false;
        return ESP_FAIL;
    }

    if (xTaskCreate(lora_tx_task, "lora_tx", 4096, service, 6, &service->tx_task_handle) != pdPASS)
    {
        ESP_LOGE(TAG, "Failed to create lora_tx task");
        service->is_running = false;
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "LoRa Service initialized.");
    lora_service_print_module_info(service);
    return ESP_OK;
}

esp_err_t lora_service_send_packet(lora_service_t *service,
                                   const packet_descriptor_t *descriptor)
{
    if (!service || !descriptor)
        return ESP_ERR_INVALID_ARG;

    if (descriptor->priority >= PRI_COUNT)
        return ESP_ERR_INVALID_ARG;

    QueueHandle_t q = service->queues[descriptor->priority];

    const int max_retries = 3;
    int retry = 0;

    BaseType_t res;

    do
    {
        res = xQueueSend(q, descriptor, pdMS_TO_TICKS(5));

        if (res == pdTRUE)
        {
            ESP_LOGD(TAG,
                     "Packet queued: type=%d pri=%d len=%d",
                     descriptor->type,
                     descriptor->priority,
                     descriptor->payload_len);

            return ESP_OK;
        }

        retry++;

        if (retry < max_retries)
        {
            vTaskDelay(pdMS_TO_TICKS(2));
        }

    } while (retry < max_retries);

    service->queue_drops[descriptor->priority]++;

    ESP_LOGW(TAG,
             "Queue %d full, packet dropped (type=%d)",
             descriptor->priority,
             descriptor->type);

    return ESP_ERR_TIMEOUT;
}

void lora_service_print_module_info(lora_service_t *service)
{
    e220_configuration_t *cfg = &service->cfg; // Yazım kolaylığı için

    ESP_LOGI(TAG, "----------------------------------------");
    ESP_LOGI(TAG, "LoRa Module Information:");
    ESP_LOGI(TAG, "  Model no.: 0x%02X", service->info.model);
    ESP_LOGI(TAG, "  Version  : 0x%02X", service->info.version);
    ESP_LOGI(TAG, "  Features : 0x%02X", service->info.features);
    ESP_LOGI(TAG, "----------------------------------------");
    ESP_LOGI(TAG, "LoRa Parameters:");
    ESP_LOGI(TAG, "  AddH : 0x%02X", cfg->addh);
    ESP_LOGI(TAG, "  AddL : 0x%02X", cfg->addl);
    ESP_LOGI(TAG, "  Chan : %d (%.3f MHz)", cfg->ch, 410.125 + cfg->ch * 1.0);
    ESP_LOGI(TAG, " ");
    uint8_t air_rate    = (cfg->reg0 & 0x07);
    uint8_t uart_parity = (cfg->reg0 >> 3) & 0x03;
    uint8_t baud_rate   = (cfg->reg0 >> 5) & 0x07;
    ESP_LOGI(TAG, "  Speed Parity Bit    : 0x%X -> %s", uart_parity, lora_e220_get_parity_desc(uart_parity));
    ESP_LOGI(TAG, "  Speed UART Baud     : 0x%X -> %s", baud_rate, lora_e220_get_baud_desc(baud_rate));
    ESP_LOGI(TAG, "  Speed Air Data Rate : 0x%X -> %s", air_rate, lora_e220_get_air_rate_desc(air_rate));
    ESP_LOGI(TAG, " ");
    uint8_t sub_packet = (cfg->reg1 >> 6) & 0x03;
    uint8_t rssi_amb   = (cfg->reg1 >> 5) & 0x01;
    uint8_t power      = (cfg->reg1 & 0x03);
    ESP_LOGI(TAG, "  Option SubPacket    : 0x%X -> %s", sub_packet, lora_e220_get_sub_packet_desc(sub_packet));
    ESP_LOGI(TAG, "  Option Trans Power  : 0x%X -> %s", power, lora_e220_get_power_desc(power));
    ESP_LOGI(TAG, "  Option RSSI Ambient : %s", rssi_amb ? "Enabled" : "Disabled");
    ESP_LOGI(TAG, " ");
    bool rssi_en    = (cfg->reg3 >> 7) & 0x01;
    bool fixed_en   = (cfg->reg3 >> 6) & 0x01;
    bool lbt_en     = (cfg->reg3 >> 4) & 0x01;
    uint8_t wor_per = (cfg->reg3 & 0x07);
    ESP_LOGI(TAG, "  TransMode WOR Per    : 0x%X -> %s", wor_per, lora_e220_get_wor_desc(wor_per));
    ESP_LOGI(TAG, "  TransMode RSSI       : %s", rssi_en ? "Enabled" : "Disabled");
    ESP_LOGI(TAG, "  TransMode Fixed      : %s", fixed_en ? "Fixed" : "Transparent");
    ESP_LOGI(TAG, "  TransMode LBT        : %s", lbt_en ? "Enabled" : "Disabled");
    ESP_LOGI(TAG, "----------------------------------------");
}
