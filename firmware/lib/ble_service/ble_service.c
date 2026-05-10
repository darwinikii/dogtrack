#include "ble_service.h"
#include "esp_log.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include <string.h>

static const char *TAG = "BLE_SVC";

#define MAX_CONNECTIONS 3
static uint16_t conn_handles[MAX_CONNECTIONS];
static uint16_t notify_handle;
static ble_service_config_t svc_config;

// UUIDs
static const ble_uuid128_t gatt_svr_svc_uuid = 
    BLE_UUID128_INIT(0xFB, 0x34, 0x9B, 0x5F, 0x80, 0x00, 0x00, 0x80, 0x00, 0x10, 0x00, 0x00, 0xCE, 0x2A, 0x61, 0xD0);

static const ble_uuid128_t gatt_svr_chr_notify_uuid =
    BLE_UUID128_INIT(0xFB, 0x34, 0x9B, 0x5F, 0x80, 0x00, 0x00, 0x80, 0x00, 0x10, 0x01, 0x00, 0xCE, 0x2A, 0x61, 0xD0);

static const ble_uuid128_t gatt_svr_chr_write_uuid =
    BLE_UUID128_INIT(0xFB, 0x34, 0x9B, 0x5F, 0x80, 0x00, 0x00, 0x80, 0x00, 0x10, 0x02, 0x00, 0xCE, 0x2A, 0x61, 0xD0);

static int gatt_svr_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt *ctxt, void *arg);
static int ble_gap_event(struct ble_gap_event *event, void *arg);

static const struct ble_gatt_svc_def gatt_svr_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &gatt_svr_svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &gatt_svr_chr_notify_uuid.u,
                .access_cb = gatt_svr_access,
                .flags = BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &notify_handle,
            },
            {
                .uuid = &gatt_svr_chr_write_uuid.u,
                .access_cb = gatt_svr_access,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
            },
            {0}
        },
    },
    {0}
};

static void add_conn_handle(uint16_t handle) {
    if (handle == BLE_HS_CONN_HANDLE_NONE) return;
    for (int i = 0; i < MAX_CONNECTIONS; i++) {
        if (conn_handles[i] == handle) return;
    }
    for (int i = 0; i < MAX_CONNECTIONS; i++) {
        if (conn_handles[i] == BLE_HS_CONN_HANDLE_NONE) {
            conn_handles[i] = handle;
            ESP_LOGI(TAG, "Handle %d tracked", handle);
            return;
        }
    }
}

static void remove_conn_handle(uint16_t handle) {
    for (int i = 0; i < MAX_CONNECTIONS; i++) {
        if (conn_handles[i] == handle) {
            conn_handles[i] = BLE_HS_CONN_HANDLE_NONE;
            ESP_LOGI(TAG, "Handle %d untracked", handle);
        }
    }
}

static int get_conn_count(void) {
    int count = 0;
    for (int i = 0; i < MAX_CONNECTIONS; i++) {
        if (conn_handles[i] != BLE_HS_CONN_HANDLE_NONE) count++;
    }
    return count;
}

static void ble_app_advertise(void) {
    if (get_conn_count() >= MAX_CONNECTIONS) return;

    struct ble_gap_adv_params adv_params;
    struct ble_hs_adv_fields fields;
    int rc;

    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (uint8_t *)svc_config.device_name;
    fields.name_len = strlen(svc_config.device_name);
    fields.name_is_complete = 1;

    rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "error setting advertisement data; rc=%d", rc);
        return;
    }

    memset(&adv_params, 0, sizeof(adv_params));
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;

    rc = ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, NULL, BLE_HS_FOREVER, &adv_params, ble_gap_event, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGE(TAG, "error enabling advertisement; rc=%d", rc);
        return;
    }
    if (rc == 0) {
        ESP_LOGI(TAG, "Advertising started as %s", svc_config.device_name);
    }
}

static void update_conn_params(uint16_t handle) {
    ble_gap_set_prefered_le_phy(handle, BLE_GAP_LE_PHY_1M_MASK, BLE_GAP_LE_PHY_1M_MASK, 0);

    struct ble_gap_upd_params params = {
        .itvl_min = 24, // 30ms
        .itvl_max = 40, // 50ms
        .latency = 0,
        .supervision_timeout = 400, // 4s
    };
    int rc = ble_gap_update_params(handle, &params);
    if (rc != 0 && rc != BLE_HS_EALREADY && rc != BLE_HS_EDONE) {
        ESP_LOGW(TAG, "Failed to initiate connection parameters update; rc=%d", rc);
    }
}

static int ble_gap_event(struct ble_gap_event *event, void *arg) {
    switch (event->type) {
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status == 0) {
                ESP_LOGI(TAG, "Connection established; handle=%d", event->connect.conn_handle);
                add_conn_handle(event->connect.conn_handle);
                if (svc_config.on_connect) svc_config.on_connect();
            } else {
                ESP_LOGW(TAG, "Connection event status=%d (handle=%d)", event->connect.status, event->connect.conn_handle);
                if (event->connect.status != 26) {
                    remove_conn_handle(event->connect.conn_handle);
                }
            }
            ble_app_advertise();
            break;

        case BLE_GAP_EVENT_DISCONNECT:
            ESP_LOGI(TAG, "Disconnect; handle=%d reason=%d (0x%x)", event->disconnect.conn.conn_handle, event->disconnect.reason, event->disconnect.reason);
            remove_conn_handle(event->disconnect.conn.conn_handle);
            if (svc_config.on_disconnect) svc_config.on_disconnect();
            ble_app_advertise();
            break;

        case BLE_GAP_EVENT_CONN_UPDATE:
            ESP_LOGI(TAG, "Connection update; handle=%d status=%d", event->conn_update.conn_handle, event->conn_update.status);
            if (event->conn_update.status == 0) {
                add_conn_handle(event->conn_update.conn_handle);
            }
            break;

        case BLE_GAP_EVENT_MTU:
            ESP_LOGI(TAG, "MTU set; handle=%d mtu=%d", event->mtu.conn_handle, event->mtu.value);
            add_conn_handle(event->mtu.conn_handle);
            update_conn_params(event->mtu.conn_handle);
            break;

        case BLE_GAP_EVENT_ADV_COMPLETE:
            ble_app_advertise();
            break;
    }
    return 0;
}

static int gatt_svr_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt *ctxt, void *arg) {
    add_conn_handle(conn_handle);

    if (ble_uuid_cmp(ctxt->chr->uuid, &gatt_svr_chr_write_uuid.u) == 0) {
        if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
            if (svc_config.on_write) {
                svc_config.on_write(ctxt->om->om_data, ctxt->om->om_len);
            }
            return 0;
        }
    }
    return BLE_ATT_ERR_UNLIKELY;
}

static void ble_on_sync(void) {
    int rc = ble_hs_util_ensure_addr(0);
    assert(rc == 0);
    ble_app_advertise();
}

static void ble_on_reset(int reason) {
    ESP_LOGE(TAG, "Resetting state; reason=%d", reason);
    for (int i = 0; i < MAX_CONNECTIONS; i++) {
        conn_handles[i] = BLE_HS_CONN_HANDLE_NONE;
    }
}

static void ble_host_task(void *param) {
    ESP_LOGI(TAG, "BLE Host Task Started");
    nimble_port_run();
    nimble_port_freertos_deinit();
}

esp_err_t ble_service_init(const ble_service_config_t *config) {
    svc_config = *config;
    
    for (int i = 0; i < MAX_CONNECTIONS; i++) {
        conn_handles[i] = BLE_HS_CONN_HANDLE_NONE;
    }

    esp_err_t ret = nimble_port_init();
    if (ret != ESP_OK) return ret;

    ble_svc_gap_init();
    ble_svc_gatt_init();

    int rc = ble_svc_gap_device_name_set(svc_config.device_name);
    if (rc != 0) return ESP_FAIL;

    rc = ble_gatts_count_cfg(gatt_svr_svcs);
    if (rc != 0) return ESP_FAIL;

    rc = ble_gatts_add_svcs(gatt_svr_svcs);
    if (rc != 0) return ESP_FAIL;

    ble_hs_cfg.sync_cb = ble_on_sync;
    ble_hs_cfg.reset_cb = ble_on_reset;

    nimble_port_freertos_init(ble_host_task);

    return ESP_OK;
}

bool ble_service_is_connected(void) {
    return get_conn_count() > 0;
}

esp_err_t ble_service_send_packet(uint8_t type, uint16_t seq, uint8_t flags, int8_t rssi, uint8_t *payload, uint8_t len) {
    if (!ble_service_is_connected()) {
        ESP_LOGW(TAG, "Cannot send BLE notification: No connected clients");
        return ESP_ERR_INVALID_STATE;
    }
    
    struct os_mbuf *om = ble_hs_mbuf_from_flat(NULL, 0);
    if (!om) return ESP_ERR_NO_MEM;

    uint8_t header[5] = {type, seq & 0xFF, (seq >> 8) & 0xFF, flags, (uint8_t)rssi};
    os_mbuf_append(om, header, 5);
    if (payload && len > 0) {
        os_mbuf_append(om, payload, len);
    }

    ESP_LOGI(TAG, "Broadcasting BLE Notification: type=%d, len=%d", type, (int)(5 + len));
    
    esp_err_t final_ret = ESP_OK;
    int sent_count = 0;

    for (int i = 0; i < MAX_CONNECTIONS; i++) {
        if (conn_handles[i] != BLE_HS_CONN_HANDLE_NONE) {
            struct os_mbuf *om_copy = ble_hs_mbuf_from_flat(om->om_data, om->om_len);
            if (!om_copy) continue;

            int rc = ble_gatts_notify_custom(conn_handles[i], notify_handle, om_copy);
            if (rc != 0) {
                ESP_LOGE(TAG, "Error notifying client %d; rc=%d", conn_handles[i], rc);
                final_ret = ESP_FAIL;
            } else {
                sent_count++;
            }
        }
    }
    
    os_mbuf_free_chain(om);
    
    return (sent_count > 0) ? ESP_OK : final_ret;
}
