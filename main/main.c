/*
 * ANCS (Apple Notification Center Service) クライアント - 最小構成
 * Removed 通知は扱わない。
 */

#include <assert.h>
#include <string.h>
#include "esp_log.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "nimble/ble.h"
#include "esp_timer.h"
#include "ble_ancs.h"
#include "esp_peripheral.h"

static const char *tag = "ANCS";

uint16_t notification_source_handle;
uint16_t data_source_handle;
uint16_t control_point_handle;
uint16_t svc_e_handle;

static uint16_t MTU_size = 23;
static uint8_t own_addr_type;

/* Data Source 受信バッファ（1秒経過後にまとめてパース） */
static struct {
    uint8_t buffer[1024];
    uint16_t len;
} data_buffer = {0};

static void data_source_flush_timer_cb(void *arg);
static esp_timer_handle_t data_source_flush_timer;
static const esp_timer_create_args_t data_source_flush_timer_args = {
    .callback = &data_source_flush_timer_cb,
    .name = "ds_flush",
};

static void data_source_flush_timer_cb(void *arg)
{
    if (data_buffer.len == 0) return;
    uint16_t consumed;
    while ((consumed = ble_receive_apple_data_source(data_buffer.buffer, data_buffer.len)) > 0) {
        data_buffer.len -= consumed;
        if (data_buffer.len > 0)
            memmove(data_buffer.buffer, data_buffer.buffer + consumed, data_buffer.len);
    }
    data_buffer.len = 0;
}

/* ANCS UUIDs */
static ble_uuid128_t APPLE_NC_UUID = BLE_UUID128_INIT(
    0xD0, 0x00, 0x2D, 0x12, 0x1E, 0x4B, 0x0F, 0xA4, 0x99, 0x4E, 0xCE, 0xB5, 0x31, 0xF4, 0x05, 0x79);
static ble_uuid128_t notification_source_uuid = BLE_UUID128_INIT(
    0xbd, 0x1d, 0xa2, 0x99, 0xe6, 0x25, 0x58, 0x8c, 0xd9, 0x42, 0x01, 0x63, 0x0d, 0x12, 0xbf, 0x9f);
static ble_uuid128_t control_point_uuid = BLE_UUID128_INIT(
    0xd9, 0xd9, 0xaa, 0xfd, 0xbd, 0x9b, 0x21, 0x98, 0xa8, 0x49, 0xe1, 0x45, 0xf3, 0xd8, 0xd1, 0x69);
static ble_uuid128_t data_source_uuid = BLE_UUID128_INIT(
    0xfb, 0x7b, 0x7c, 0xce, 0x6a, 0xb3, 0x44, 0xbe, 0xb5, 0x4b, 0xd6, 0x24, 0xe9, 0xc6, 0xea, 0x22);

static const ble_noti_attr_list_t noti_attr_list[] = {
    { NotificationAttributeIDAppIdentifier, 0 },
    { NotificationAttributeIDTitle, 0xFFFF },
    { NotificationAttributeIDSubtitle, 0xFFFF },
    { NotificationAttributeIDMessage, 0xFFFF },
    { NotificationAttributeIDMessageSize, 0 },
    { NotificationAttributeIDDate, 0 },
    { NotificationAttributeIDPositiveActionLabel, 0 },
    { NotificationAttributeIDNegativeActionLabel, 0 },
};

extern void ble_store_config_init(void);

static void ble_ancs_advertise(void);
static int ble_ancs_gap_event(struct ble_gap_event *event, void *arg);

static void ble_get_notification_attributes(uint16_t conn_handle, uint16_t cp_handle,
    uint8_t *notificationUID, uint8_t num_attr, const ble_noti_attr_list_t *list)
{
    uint8_t cmd[600];
    uint32_t idx = 0;
    cmd[idx++] = CommandIDGetNotificationAttributes;
    memcpy(&cmd[idx], notificationUID, ESP_NOTIFICATIONUID_LEN);
    idx += ESP_NOTIFICATIONUID_LEN;
    for (uint8_t i = 0; i < num_attr; i++) {
        cmd[idx++] = list[i].noti_attribute_id;
        if (list[i].attribute_len > 0) {
            cmd[idx++] = (uint8_t)(list[i].attribute_len & 0xFF);
            cmd[idx++] = (uint8_t)(list[i].attribute_len >> 8);
        }
    }
    ble_gattc_write_flat(conn_handle, cp_handle, cmd, idx, NULL, NULL);
}

static void ble_perform_notification_action(uint8_t *notificationUID, uint8_t ActionID,
    uint16_t conn_handle, uint16_t cp_handle)
{
    uint8_t buf[8];
    buf[0] = CommandIDPerformNotificationAction;
    memcpy(&buf[1], notificationUID, ESP_NOTIFICATIONUID_LEN);
    buf[5] = ActionID;
    ble_gattc_write_flat(conn_handle, cp_handle, buf, 6, NULL, NULL);
}

static int ancs_subscribe_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
    struct ble_gatt_attr *attr, void *arg)
{
    (void)conn_handle; (void)error; (void)attr; (void)arg;
    return 0;
}

static int ancs_dsc_discovered_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
    uint16_t chr_val_handle, const struct ble_gatt_dsc *dsc, void *arg)
{
    (void)chr_val_handle; (void)arg;
    int rc = 0;
    if (error->status == 0 && ble_uuid_cmp(&dsc->uuid.u, BLE_UUID16_DECLARE(BLE_GATT_DSC_CLT_CFG_UUID16)) == 0) {
        uint8_t cccd[2] = { 0x01, 0x00 };
        rc = ble_gattc_write_flat(conn_handle, dsc->handle, cccd, 2, ancs_subscribe_cb, NULL);
    } else if (error->status != 0) {
        rc = error->status;
    }
    return rc;
}

static int ancs_chr_discovered_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
    const struct ble_gatt_chr *chr, void *arg)
{
    (void)arg;
    int rc = 0;
    if (error->status == 0) {
        if ((chr->properties & BLE_GATT_CHR_PROP_NOTIFY) && ble_uuid_cmp(&chr->uuid.u, &notification_source_uuid.u) == 0) {
            notification_source_handle = chr->val_handle;
            rc = ble_gattc_disc_all_dscs(conn_handle, chr->val_handle, svc_e_handle, ancs_dsc_discovered_cb, NULL);
        } else if ((chr->properties & BLE_GATT_CHR_PROP_NOTIFY) && ble_uuid_cmp(&chr->uuid.u, &data_source_uuid.u) == 0) {
            data_source_handle = chr->val_handle;
            rc = ble_gattc_disc_all_dscs(conn_handle, chr->val_handle, svc_e_handle, ancs_dsc_discovered_cb, NULL);
        } else if ((chr->properties & BLE_GATT_CHR_PROP_WRITE) && ble_uuid_cmp(&chr->uuid.u, &control_point_uuid.u) == 0) {
            control_point_handle = chr->val_handle;
        }
    } else {
        rc = error->status;
    }
    return rc;
}

static int ancs_svc_discovered_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
    const struct ble_gatt_svc *svc, void *arg)
{
    (void)arg;
    if (error->status != 0) return error->status;
    if (!svc) return -1;
    svc_e_handle = svc->end_handle;
    return ble_gattc_disc_all_chrs(conn_handle, svc->start_handle, svc->end_handle, ancs_chr_discovered_cb, NULL);
}

static void ble_ancs_advertise(void)
{
    struct ble_gap_adv_params adv_params;
    struct ble_hs_adv_fields fields;
    int rc;

    ble_gap_adv_stop();

    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.tx_pwr_lvl_is_present = 1;
    fields.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;
    fields.name = (uint8_t *)ble_svc_gap_device_name();
    fields.name_len = strlen(ble_svc_gap_device_name());
    fields.name_is_complete = 1;
    fields.num_uuids16 = 1;
    fields.uuids16_is_complete = 1;

    rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) { ESP_LOGE(tag, "adv_set_fields rc=%d", rc); return; }

    memset(&adv_params, 0, sizeof(adv_params));
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    rc = ble_gap_adv_start(own_addr_type, NULL, BLE_HS_FOREVER, &adv_params, ble_ancs_gap_event, NULL);
    if (rc != 0) ESP_LOGE(tag, "adv_start rc=%d", rc);
}

static int ble_ancs_gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    struct ble_gap_conn_desc desc;
    int rc;

    switch (event->type) {

    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status != 0) {
            ble_ancs_advertise();
            return 0;
        }
        rc = ble_gap_security_initiate(event->connect.conn_handle);
        if (rc != 0) {
            ble_gap_terminate(event->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        ble_ancs_advertise();
        return 0;

    case BLE_GAP_EVENT_CONN_UPDATE:
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        ble_ancs_advertise();
        return 0;

    case BLE_GAP_EVENT_ENC_CHANGE:
        rc = ble_gattc_disc_svc_by_uuid(event->enc_change.conn_handle, &APPLE_NC_UUID.u, ancs_svc_discovered_cb, NULL);
        return (rc != 0) ? rc : 0;

    case BLE_GAP_EVENT_NOTIFY_RX: {
        uint8_t *om_data = event->notify_rx.om->om_data;
        uint16_t om_len = event->notify_rx.om->om_len;
        uint16_t conn = event->notify_rx.conn_handle;

        if (event->notify_rx.attr_handle == notification_source_handle) {
            if (om_len < 8) return 0;
            /* Removed は無視 */
            if (om_data[0] == EventIDNotificationRemoved)
                return 0;
            ble_receive_apple_notification_source(om_data, om_len);
            if (om_data[0] == EventIDNotificationAdded) {
                uint8_t *notificationUID = &om_data[4];
                ble_get_notification_attributes(conn, control_point_handle, notificationUID,
                    sizeof(noti_attr_list) / sizeof(noti_attr_list[0]), noti_attr_list);
            }
        } else if (event->notify_rx.attr_handle == data_source_handle) {
            uint16_t chunk_len = om_len;
            uint16_t space = sizeof(data_buffer.buffer) - data_buffer.len;
            if (chunk_len > space) {
                data_buffer.len = 0;
                space = sizeof(data_buffer.buffer);
            }
            if (chunk_len <= space) {
                memcpy(&data_buffer.buffer[data_buffer.len], om_data, chunk_len);
                data_buffer.len += chunk_len;
            }
            esp_timer_stop(data_source_flush_timer);
            esp_timer_start_once(data_source_flush_timer, 1000000);
        }
        return 0;
    }

    case BLE_GAP_EVENT_SUBSCRIBE:
    case BLE_GAP_EVENT_NOTIFY_TX:
        return 0;

    case BLE_GAP_EVENT_MTU:
        MTU_size = event->mtu.value;
        return 0;

    case BLE_GAP_EVENT_REPEAT_PAIRING:
        rc = ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc);
        if (rc == 0) ble_store_util_delete_peer(&desc.peer_id_addr);
        return BLE_GAP_REPEAT_PAIRING_RETRY;

    case BLE_GAP_EVENT_PASSKEY_ACTION: {
        struct ble_sm_io pkey = {0};
        int key = 0;
        if (event->passkey.params.action == BLE_SM_IOACT_DISP) {
            pkey.action = BLE_SM_IOACT_DISP;
            pkey.passkey = 123456;
            ble_sm_inject_io(event->passkey.conn_handle, &pkey);
        } else if (event->passkey.params.action == BLE_SM_IOACT_NUMCMP) {
            pkey.action = BLE_SM_IOACT_NUMCMP;
            pkey.numcmp_accept = scli_receive_key(&key) ? key : 0;
            ble_sm_inject_io(event->passkey.conn_handle, &pkey);
        } else if (event->passkey.params.action == BLE_SM_IOACT_OOB) {
            pkey.action = BLE_SM_IOACT_OOB;
            ble_sm_inject_io(event->passkey.conn_handle, &pkey);
        } else if (event->passkey.params.action == BLE_SM_IOACT_INPUT) {
            pkey.action = BLE_SM_IOACT_INPUT;
            pkey.passkey = scli_receive_key(&key) ? key : 0;
            ble_sm_inject_io(event->passkey.conn_handle, &pkey);
        }
        return 0;
    }

    default:
        return 0;
    }
}

static void ble_ancs_on_reset(int reason)
{
    (void)reason;
}

static void ble_ancs_on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    assert(rc == 0);
    rc = ble_hs_id_infer_auto(0, &own_addr_type);
    if (rc != 0) { ESP_LOGE(tag, "id_infer_auto rc=%d", rc); return; }
    uint8_t addr[6];
    ble_hs_id_copy_addr(own_addr_type, addr, NULL);
    ESP_LOGI(tag, "Address: ");
    print_addr(addr);
    ESP_LOGI(tag, "\n");
    ble_ancs_advertise();
}

static void ble_ancs_host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        ret = nvs_flash_init();
    }
    if (ret != ESP_OK) { ESP_LOGE(tag, "nvs_flash_init failed"); return; }

    ret = nimble_port_init();
    if (ret != ESP_OK) { ESP_LOGE(tag, "nimble_port_init failed"); return; }

    ble_hs_cfg.reset_cb = ble_ancs_on_reset;
    ble_hs_cfg.sync_cb = ble_ancs_on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_our_key_dist |= BLE_SM_PAIR_KEY_DIST_ENC;
    ble_hs_cfg.sm_their_key_dist |= BLE_SM_PAIR_KEY_DIST_ENC;
    ble_hs_cfg.sm_sc = 0;

    ble_svc_gap_device_name_set("nimble-ancs");

    esp_timer_create(&data_source_flush_timer_args, &data_source_flush_timer);

    ble_store_config_init();
    nimble_port_freertos_init(ble_ancs_host_task);
}
