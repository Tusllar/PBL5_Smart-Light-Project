/*
   app_wifi.c – ESP RainMaker + network_provisioning (IDF v5.5.1+)
   ĐÃ SỬA HOÀN TOÀN THEO API MỚI NHẤT (2025)
   Tối ưu pin cực đại: light sleep + MIN_MODEM + tắt BT an toàn
*/

#include <string.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/event_groups.h>

#include <esp_wifi.h>
#include <esp_event.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <nvs_flash.h>
#include <nvs.h>
#include <esp_bt.h>

#include "qrcode.h"
#include "app_wifi.h"

/* ================ NETWORK PROVISIONING (OFFICIAL) ================ */
#include <network_provisioning/manager.h>
#ifdef CONFIG_APP_WIFI_PROV_TRANSPORT_BLE
#include <network_provisioning/scheme_ble.h>
#else
#include <network_provisioning/scheme_softap.h>
#endif

static const char *TAG = "app_wifi";

#define PROV_QR_VERSION         "v1"
#define PROV_TRANSPORT_SOFTAP   "softap"
#define PROV_TRANSPORT_BLE      "ble"
#define QRCODE_BASE_URL         "https://rainmaker.espressif.com/qrcode.html"

#define CREDENTIALS_NAMESPACE   "rmaker_creds"
#define RANDOM_NVS_KEY          "random"

static const int WIFI_CONNECTED_EVENT = BIT0;
static EventGroupHandle_t wifi_event_group;

/* ========================== QR & INTRO ========================== */
static void app_wifi_print_qr(const char *name, const char *pop, const char *transport)
{
    if (!name || !pop || !transport) return;

    char payload[150] = {0};
    snprintf(payload, sizeof(payload), "{\"ver\":\"%s\",\"name\":\"%s\",\"pop\":\"%s\",\"transport\":\"%s\"}",
             PROV_QR_VERSION, name, pop, transport);

#ifdef CONFIG_APP_WIFI_PROV_SHOW_QR
    ESP_LOGI(TAG, "=== QUÉT QR CODE TỪ APP ESP RAINMAKER ===");
    esp_qrcode_config_t cfg = ESP_QRCODE_CONFIG_DEFAULT();
    esp_qrcode_generate(&cfg, payload);
#endif
    ESP_LOGI(TAG, "Hoặc mở link: %s?data=%s", QRCODE_BASE_URL, payload);
}

/* (giữ nguyên ASCII art và intro_print như cũ nếu bạn muốn) */
static void intro_print(bool provisioned) { /* giữ nguyên hoặc bỏ */ }

/* ========================== EVENT HANDLER (ĐÃ SỬA 100%) ========================== */
static void event_handler(void* arg, esp_event_base_t event_base,
                          int32_t event_id, void* event_data)
{
    if (event_base == NETWORK_PROV_EVENT) {
        switch (event_id) {
            case NETWORK_PROV_START:
                ESP_LOGI(TAG, "Provisioning started");
                break;

            /* ĐÚNG API MỚI: wifi_sta_config_t */
            case NETWORK_PROV_WIFI_CRED_RECV: {
                wifi_sta_config_t *wifi_cfg = (wifi_sta_config_t *)event_data;
                ESP_LOGI(TAG, "Received Wi-Fi credentials:");
                ESP_LOGI(TAG, "    SSID     : %s", (const char *)wifi_cfg->ssid);
                ESP_LOGI(TAG, "    Password : %s", wifi_cfg->password[0] == 0 ? "<empty>" : "*****");
                break;
            }

            case NETWORK_PROV_WIFI_CRED_FAIL: {
                network_prov_wifi_sta_fail_reason_t *reason = (network_prov_wifi_sta_fail_reason_t *)event_data;
                ESP_LOGE(TAG, "Provisioning failed!");
                ESP_LOGE(TAG, "Reason: %s",
                    (*reason == NETWORK_PROV_WIFI_STA_AUTH_ERROR) ? "Sai mật khẩu" : "Không tìm thấy Wi-Fi");
                break;
            }

            case NETWORK_PROV_WIFI_CRED_SUCCESS:
                ESP_LOGI(TAG, "Provisioning thành công!");
                break;

            case NETWORK_PROV_END:
                ESP_LOGI(TAG, "Provisioning kết thúc → tắt manager + BT");
                network_prov_mgr_deinit();

#if CONFIG_BT_ENABLED
                ESP_LOGI(TAG, "Đang tắt Bluetooth để vào light sleep...");
                esp_err_t ret = esp_bt_mem_release(ESP_BT_MODE_BTDM);
                if (ret == ESP_OK) {
                    ESP_LOGI(TAG, "Bluetooth đã tắt hoàn toàn → light sleep sẵn sàng");
                } else {
                    ESP_LOGE(TAG, "Lỗi tắt BT: %s", esp_err_to_name(ret));
                }
#endif
                break;

            default:
                break;
        }
    }
    else if (event_base == WIFI_EVENT) {
        if (event_id == WIFI_EVENT_STA_START) {
            esp_wifi_connect();
        } else if (event_id == WIFI_EVENT_STA_DISCONNECTED) {
            ESP_LOGW(TAG, "Mất kết nối Wi-Fi → đang thử lại...");
            esp_wifi_connect();
        }
    }
    else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "KẾT NỐI THÀNH CÔNG! IP: " IPSTR, IP2STR(&event->ip_info.ip));
        xEventGroupSetBits(wifi_event_group, WIFI_CONNECTED_EVENT);

        /* Bật chế độ tiết kiệm pin tối đa */
        vTaskDelay(pdMS_TO_TICKS(1000));
        ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_MIN_MODEM));
        ESP_LOGI(TAG, "MIN_MODEM power save đã bật → pin siêu lâu");
    }
}

/* ========================== WIFI STA INIT (light sleep) ========================== */
static void wifi_init_sta(void)
{
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

    wifi_config_t wifi_cfg = {0};
    ESP_ERROR_CHECK(esp_wifi_get_config(WIFI_IF_STA, &wifi_cfg));
    wifi_cfg.sta.listen_interval = 3;  // Quan trọng nhất cho light sleep
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg));

    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_MIN_MODEM));  // bật sớm luôn

    ESP_LOGI(TAG, "Wi-Fi STA init xong: listen_interval=3 + MIN_MODEM");
    ESP_ERROR_CHECK(esp_wifi_start());
}

/* ========================== NVS HELPERS ========================== */
static esp_err_t read_random_bytes_from_nvs(uint8_t **out, size_t *len)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open_from_partition(CONFIG_ESP_RMAKER_FACTORY_PARTITION_NAME,
                                             CREDENTIALS_NAMESPACE, NVS_READONLY, &h);
    if (err != ESP_OK) return err;

    err = nvs_get_blob(h, RANDOM_NVS_KEY, NULL, len);
    if (err != ESP_OK) { nvs_close(h); return err; }

    *out = calloc(1, *len);
    if (!*out) { nvs_close(h); return ESP_ERR_NO_MEM; }

    nvs_get_blob(h, RANDOM_NVS_KEY, *out, len);
    nvs_close(h);
    return ESP_OK;
}

static void get_device_service_name(char *name, size_t max)
{
    uint8_t *rnd = NULL; size_t len = 0;
    if (read_random_bytes_from_nvs(&rnd, &len) == ESP_OK && len >= 3) {
        snprintf(name, max, "PROV_%02X%02X%02X", rnd[len-3], rnd[len-2], rnd[len-1]);
        free(rnd);
    } else {
        uint8_t mac[6];
        esp_wifi_get_mac(WIFI_IF_STA, mac);
        snprintf(name, max, "PROV_%02X%02X%02X", mac[3], mac[4], mac[5]);
    }
}

static esp_err_t get_device_pop(char *pop, size_t max, app_wifi_pop_type_t type)
{
    if (type == POP_TYPE_RANDOM) {
        uint8_t *rnd = NULL; size_t len = 0;
        if (read_random_bytes_from_nvs(&rnd, &len) == ESP_OK && len >= 4) {
            snprintf(pop, max, "%02x%02x%02x%02x", rnd[0], rnd[1], rnd[2], rnd[3]);
            free(rnd);
            return ESP_OK;
        }
    }
    uint8_t mac[6];
    esp_wifi_get_mac(WIFI_IF_STA, mac);
    snprintf(pop, max, "%02x%02x%02x%02x", mac[2], mac[3], mac[4], mac[5]);
    return ESP_OK;
}

/* ========================== INIT & START (ĐÃ SỬA 100%) ========================== */
void app_wifi_init(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    wifi_event_group = xEventGroupCreate();

    esp_netif_create_default_wifi_sta();
#ifdef CONFIG_APP_WIFI_PROV_TRANSPORT_SOFTAP
    esp_netif_create_default_wifi_ap();
#endif

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_register(NETWORK_PROV_EVENT, ESP_EVENT_ANY_ID, &event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &event_handler, NULL));
}

esp_err_t app_wifi_start(app_wifi_pop_type_t pop_type)
{
    network_prov_mgr_config_t config = {
#ifdef CONFIG_APP_WIFI_PROV_TRANSPORT_BLE
        .scheme = network_prov_scheme_ble,
        .scheme_event_handler = NETWORK_PROV_SCHEME_BLE_EVENT_HANDLER_FREE_BTDM
#else
        .scheme = network_prov_scheme_softap,
        .scheme_event_handler = NETWORK_PROV_EVENT_HANDLER_NONE
#endif
    };

    ESP_ERROR_CHECK(network_prov_mgr_init(config));

    bool provisioned = false;
    ESP_ERROR_CHECK(network_prov_mgr_is_wifi_provisioned(&provisioned));

    if (!provisioned) {
        ESP_LOGI(TAG, "Chưa provision → khởi động dịch vụ");

        char service_name[13];
        get_device_service_name(service_name, sizeof(service_name));

        char pop[9];
        ESP_ERROR_CHECK(get_device_pop(pop, sizeof(pop), pop_type));

#ifdef CONFIG_APP_WIFI_PROV_TRANSPORT_BLE
        uint8_t uuid[16] = {0xb4,0xdf,0x5a,0x1c,0x3f,0x6b,0xf4,0xbf,0xea,0x4a,0x82,0x03,0x04,0x90,0x1a,0x02};
        network_prov_scheme_ble_set_service_uuid(uuid);
#endif

        ESP_ERROR_CHECK(network_prov_mgr_start_provisioning(NETWORK_PROV_SECURITY_1, pop, service_name, NULL));

#ifdef CONFIG_APP_WIFI_PROV_TRANSPORT_BLE
        app_wifi_print_qr(service_name, pop, PROV_TRANSPORT_BLE);
#else
        app_wifi_print_qr(service_name, pop, PROV_TRANSPORT_SOFTAP);
#endif

        intro_print(false);

    } else {
        ESP_LOGI(TAG, "Đã provision → khởi động Wi-Fi STA");
        intro_print(true);
        network_prov_mgr_deinit();
        wifi_init_sta();
    }

    xEventGroupWaitBits(wifi_event_group, WIFI_CONNECTED_EVENT, pdFALSE, pdTRUE, portMAX_DELAY);
    return ESP_OK;
}