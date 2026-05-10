#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define LORA_MAGIC_VALUE 0xCA
#define MAX_FRAME_PAYLOAD_SIZE 200
#define MAX_PAYLOAD_SIZE MAX_FRAME_PAYLOAD_SIZE - sizeof(packet_header_t)
#define MAX_PACKETS_IN_FRAME 10
#define MAX_PENDING_ACKS 15
#define LORA_RETRY_COUNT 3
#define LORA_RETRY_INTERVAL_MS 5000

/* -------------------------------------------------
 * Enums
 * ------------------------------------------------- */

typedef enum {
    PRI_IMMEDIATE = 0, // nearly immdiate
    PRI_CRITICAL  = 1, // alarm
    PRI_HIGH      = 2, // tracking
    PRI_NORMAL    = 3, // status
    PRI_LOW       = 4, // debug
    PRI_COUNT     = 5
} packet_priority_t;

typedef enum {
    PKT_NONE            = 0x00,
    PKT_PING            = 0x01,
    PKT_PONG            = 0x02,
    PKT_ACK             = 0x03,
    PKT_DEBUG_STRING    = 0x04,
    PKT_ERROR           = 0x05,

    PKT_GPS_FULL        = 0x10,
    PKT_GPS_PART        = 0x11,
    PKT_GPS_EVENT       = 0x12,

    PKT_MOTION_STATE    = 0x20,
    PKT_IMU_EVENT       = 0x21,
    PKT_IMU_RAW         = 0x22,

    PKT_POWER_STATUS    = 0x30,
    PKT_POWER_EVENT     = 0x31,

    PKT_RF_STATUS       = 0x40,
    PKT_RF_EVENT        = 0x41,

    PKT_SYS_STATUS      = 0x50,
    PKT_SYS_EVENT       = 0x51,
} packet_type_t;

typedef enum {
    FLAG_NONE            = 0x00,
    FLAG_ACK_REQUIRED    = 0x01,
    FLAG_REJECTED_PACKET = 0x02,
    FLAG_HAS_NEXT        = 0x04,
    FLAG_RESERVED        = 0x08
} packet_flags_t;

typedef enum {
    GPS_F_LATLON   = 1 << 0,
    GPS_F_ALT      = 1 << 1,
    GPS_F_SPEED    = 1 << 2,
    GPS_F_HEADING  = 1 << 3,
    GPS_F_SATS     = 1 << 4,
    GPS_F_HDOP     = 1 << 5
} gps_part_mask_t;

typedef enum {
    GPS_EVT_FIX_LOST = 1,
    GPS_EVT_FIX_OK,
    GPS_EVT_FIX_CHANGE
} gps_event_type_t;

typedef enum {
    IMU_EVT_TILTED = 1,
    IMU_EVT_INVERTED
} imu_event_type_t;

typedef enum {
    PWR_EVT_LOW = 1,
    PWR_EVT_CRITICAL
} power_event_type_t;

#pragma pack(push, 1)

/* -------------------------------------------------
 * Air Protocol Structures (Wire Format)
 * ------------------------------------------------- */

struct packet_header {
    uint8_t  magic;
    uint8_t  type;
    uint16_t seq;
    uint8_t  flags;
};
typedef struct packet_header packet_header_t;

typedef struct {
    packet_header_t header;
    uint8_t payload[MAX_PAYLOAD_SIZE];
    size_t payload_len;
    int64_t receive_us;
    int8_t rssi;
} rx_packet_t;

/* -------------------------------------------------
 * Internal Service Structures (Queuing/Processing)
 * ------------------------------------------------- */

/**
 * @brief Internal descriptor for packets in queues
 * Includes metadata not sent over the air
 * Matches the format sent over BLE for easy mapping
 */
typedef struct {
    uint8_t           type;         // packet_type_t
    uint8_t           priority;     // packet_priority_t
    uint32_t          timestamp;
    bool              mergeable;
    uint8_t           header_flags;
    uint8_t           payload_len;
    uint8_t           payload[MAX_PAYLOAD_SIZE];
} packet_descriptor_t;

/* -------------------------------------------------
 * E220 Hardware Bitfields
 * ------------------------------------------------- */

typedef struct {
    uint8_t air_data_rate : 3;
    uint8_t uart_parity   : 2;
    uint8_t uart_baud_rate: 3;
} e220_speed_t;

typedef struct {
    uint8_t transmission_power : 2;
    uint8_t reserved           : 3;
    uint8_t rssi_ambient_noise : 1;
    uint8_t sub_packet_setting : 2;
} e220_option_t;

typedef struct {
    uint8_t wor_period        : 3;
    uint8_t reserved2         : 1;
    uint8_t enable_lbt        : 1;
    uint8_t reserved          : 1;
    uint8_t fixed_transmission : 1;
    uint8_t enable_rssi       : 1;
} e220_trans_mode_t;

typedef struct __attribute__((packed)) {
    uint8_t command;           /* C0 = save, C2 = temporary (set by driver) */
    uint8_t starting_address;  /* always 0x00 for full config               */
    uint8_t length;            /* always 0x08                               */
    uint8_t addh;              /* REG 0x00 – address high byte              */
    uint8_t addl;              /* REG 0x01 – address low byte               */
    uint8_t reg0;              /* REG 0x02 – UART / air-rate                */
    uint8_t reg1;              /* REG 0x03 – sub-packet / power             */
    uint8_t ch;                /* REG 0x04 – channel (0-83)                 */
    uint8_t reg3;              /* REG 0x05 – RSSI / LBT / WOR               */
    uint8_t crypt_h;           /* REG 0x06 – key high (write-only)          */
    uint8_t crypt_l;           /* REG 0x07 – key low  (write-only)          */
} e220_configuration_t;

typedef struct {
    uint8_t model;
    uint8_t version;
    uint8_t features;
} e220_module_info_t;

/* -------------------------------------------------
 * Payload Structures
 * ------------------------------------------------- */

typedef struct {
    uint16_t seq;
    int8_t rssi_seen;
} pkt_ack_t;

typedef struct {
    uint32_t timestamp;
} pkt_ping_t;

typedef struct {
    uint32_t timestamp;
    uint16_t process_ms;
} pkt_pong_t;

typedef struct {
    int32_t lat;
    int32_t lon;
    int32_t alt;
    uint16_t speed;
    uint16_t heading_deg;
    uint8_t sats;
    uint8_t hdop;
} pkt_gps_full_t;

typedef struct {
    uint8_t mask;
    int32_t lat;
    int32_t lon;
    int32_t alt;
    uint16_t speed;
    uint16_t heading_deg;
    uint8_t sats;
    uint8_t fix_type;
    uint8_t hdop;
} pkt_gps_part_t;

typedef struct {
    uint8_t event;
    uint8_t fix_type;
} pkt_gps_event_t;

typedef struct {
    uint8_t state;
} pkt_motion_state_t;

typedef struct {
    uint8_t event;
} pkt_imu_event_t;

typedef struct {
    uint16_t vbat;
} pkt_power_status_t;

typedef struct {
    uint8_t event;
    uint16_t vbat;
} pkt_power_event_t;

typedef struct {
    int8_t rssi;
    int8_t snr;
    uint16_t retry_count;
} pkt_rf_status_t;

typedef struct {
    uint32_t uptime_s;
    int8_t temp_c;
    uint8_t reset_reason;
} pkt_sys_status_t;

typedef struct {
    packet_priority_t priority;
    bool              mergeable;
    uint8_t           packet_count;
    uint8_t           payload_len;
    uint8_t           payload[MAX_FRAME_PAYLOAD_SIZE];
} lora_frame_t;

#pragma pack(pop)
