#include <string.h>

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"

#include "wifi.h"

bool wifi_debug_prints = false;
bool wifi_connected = false;
static bool cyw43_initialized = false;
static char connected_ssid[WIFI_SSID_MAX_LENGTH + 1] = "";

void wifi_set_host_name(const char* hostname) {
    cyw43_arch_lwip_begin();
    struct netif *n = &cyw43_state.netif[CYW43_ITF_STA];
    netif_set_hostname(n, hostname);
    netif_set_up(n);
    cyw43_arch_lwip_end();
}

// Start the Wi-Fi chip in station mode, once. hostname must stay valid for the
// life of the program (lwIP keeps the pointer).
static int wifi_init(const char* hostname)
{
    if (cyw43_initialized) {
        return WIFI_STATUS_SUCESS;
    }
    if (cyw43_arch_init()) {
        printf("failed to initialise cyw43_arch_init\n");
        return 1;
    }
    cyw43_initialized = true;
    cyw43_arch_enable_sta_mode();
    wifi_set_host_name(hostname);
    if(wifi_debug_prints) {
        printf("Wi-Fi Hostname set to: \"%s\"\n", hostname);
    }
    return WIFI_STATUS_SUCESS;
}

static void set_connected(const char* ssid)
{
    strncpy(connected_ssid, ssid, WIFI_SSID_MAX_LENGTH);
    connected_ssid[WIFI_SSID_MAX_LENGTH] = '\0';
    wifi_connected = true;
}

int wifi_start(const char* wifi_ssid, const char* wifi_password, const char* hostname)
{
    return wifi_start_timeout(wifi_ssid, wifi_password, hostname, WIFI_CONNECT_DEFAULT_TIMEOUT_MS);
}

int wifi_start_timeout(const char* wifi_ssid, const char* wifi_password, const char* hostname, uint32_t wifi_connect_timeout_ms)
{
    if(wifi_connected) {
        wifi_stop();
    }

    int init_status = wifi_init(hostname);
    if (init_status != WIFI_STATUS_SUCESS) {
        return init_status;
    }

    if(wifi_debug_prints) {
        printf("TCP Server connecting to Wi-Fi: \"%s\"\n", wifi_ssid);
    }
    if (cyw43_arch_wifi_connect_timeout_ms(wifi_ssid, wifi_password, CYW43_AUTH_WPA2_MIXED_PSK, wifi_connect_timeout_ms)) {
        if(wifi_debug_prints) {
            printf("TCP Server failed to connect to wifi network \"%s\"\n", wifi_ssid);
        }
        // Do not deinit here — caller may retry. CYW43 stays initialized.
        return 2;
    } else {
        if(wifi_debug_prints) {
            printf("TCP Server Wi-Fi Connected: \"%s\"\n", wifi_ssid);
        }
    }

    set_connected(wifi_ssid);
    return WIFI_STATUS_SUCESS;
}

int wifi_stop(void)
{
    wifi_connected = false;
    connected_ssid[0] = '\0';
    if (cyw43_initialized) {
        cyw43_arch_deinit();
        cyw43_initialized = false;
    }
    return WIFI_STATUS_SUCESS;
}

// ---------------------------------------------------------------------------
// Scanning and multi-network connect
// ---------------------------------------------------------------------------
typedef struct {
    char ssid[WIFI_SSID_MAX_LENGTH + 1];
    int16_t rssi;  // best seen, in dBm
} wifi_scan_entry_t;

static wifi_scan_entry_t scan_results[WIFI_SCAN_MAX_RESULTS];
static volatile unsigned int scan_result_count = 0;

// Called by the cyw43 driver for every access point found (several per SSID,
// one per access point/band); keeps the strongest signal per SSID.
static int scan_result_callback(void* env, const cyw43_ev_scan_result_t* result)
{
    (void)env;
    if (result == NULL || result->ssid_len == 0 || result->ssid_len > WIFI_SSID_MAX_LENGTH) {
        return 0;
    }
    char ssid[WIFI_SSID_MAX_LENGTH + 1];
    memcpy(ssid, result->ssid, result->ssid_len);
    ssid[result->ssid_len] = '\0';

    for (unsigned int i = 0; i < scan_result_count; i++) {
        if (strcmp(scan_results[i].ssid, ssid) == 0) {
            if (result->rssi > scan_results[i].rssi) {
                scan_results[i].rssi = result->rssi;
            }
            return 0;
        }
    }
    if (scan_result_count < WIFI_SCAN_MAX_RESULTS) {
        strcpy(scan_results[scan_result_count].ssid, ssid);
        scan_results[scan_result_count].rssi = result->rssi;
        scan_result_count++;
    }
    return 0;
}

static void wifi_scan_blocking(void)
{
    scan_result_count = 0;
    cyw43_wifi_scan_options_t options = {0};
    if (cyw43_wifi_scan(&cyw43_state, &options, NULL, scan_result_callback) != 0) {
        if (wifi_debug_prints) {
            printf("Wi-Fi scan failed to start\n");
        }
        return;
    }
    absolute_time_t deadline = make_timeout_time_ms(WIFI_SCAN_TIMEOUT_MS);
    while (cyw43_wifi_scan_active(&cyw43_state) && absolute_time_diff_us(get_absolute_time(), deadline) > 0) {
        sleep_ms(50);
    }
}

// RSSI from the last scan, or INT16_MIN if the SSID wasn't seen.
static int16_t scanned_rssi(const char* ssid)
{
    for (unsigned int i = 0; i < scan_result_count; i++) {
        if (strcmp(scan_results[i].ssid, ssid) == 0) {
            return scan_results[i].rssi;
        }
    }
    return INT16_MIN;
}

int wifi_start_multi(const wifi_network_t* networks, unsigned int network_count,
                     const char* hostname, uint32_t per_network_timeout_ms)
{
    if (networks == NULL || network_count == 0) {
        return 2;
    }

    int init_status = wifi_init(hostname);
    if (init_status != WIFI_STATUS_SUCESS) {
        return init_status;
    }

    // Leave the current network, but keep the chip and lwIP running.
    if (wifi_connected || cyw43_wifi_link_status(&cyw43_state, CYW43_ITF_STA) != CYW43_LINK_DOWN) {
        cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
        wifi_connected = false;
        connected_ssid[0] = '\0';
    }

    wifi_scan_blocking();

    // Order: networks seen in the scan, strongest first; then the rest in list order.
    unsigned int order[network_count];
    int16_t rssi[network_count];
    for (unsigned int i = 0; i < network_count; i++) {
        order[i] = i;
        rssi[i] = scanned_rssi(networks[i].ssid);
    }
    for (unsigned int i = 1; i < network_count; i++) {  // stable insertion sort by RSSI
        unsigned int current = order[i];
        unsigned int j = i;
        while (j > 0 && rssi[order[j - 1]] < rssi[current]) {
            order[j] = order[j - 1];
            j--;
        }
        order[j] = current;
    }

    for (unsigned int k = 0; k < network_count; k++) {
        const wifi_network_t* network = &networks[order[k]];
        if (network->ssid == NULL || network->ssid[0] == '\0') {
            continue;
        }
        if (wifi_debug_prints) {
            if (rssi[order[k]] == INT16_MIN) {
                printf("Wi-Fi: trying \"%s\" (not seen in scan)\n", network->ssid);
            } else {
                printf("Wi-Fi: trying \"%s\" (%d dBm)\n", network->ssid, rssi[order[k]]);
            }
        }
        if (cyw43_arch_wifi_connect_timeout_ms(network->ssid, network->password,
                                               CYW43_AUTH_WPA2_MIXED_PSK, per_network_timeout_ms) == 0) {
            set_connected(network->ssid);
            if (wifi_debug_prints) {
                printf("Wi-Fi: connected to \"%s\"\n", network->ssid);
            }
            return WIFI_STATUS_SUCESS;
        }
    }
    return 2;
}

const char* wifi_connected_ssid(void)
{
    return connected_ssid;
}

bool wifi_link_up(void)
{
    if (!cyw43_initialized) {
        return false;
    }
    cyw43_arch_lwip_begin();
    int status = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
    cyw43_arch_lwip_end();
    return status == CYW43_LINK_UP;
}

int32_t wifi_get_rssi(void)
{
    if (!wifi_connected) return 0;
    int32_t rssi = 0;
    cyw43_wifi_get_rssi(&cyw43_state, &rssi);
    return rssi;
}
