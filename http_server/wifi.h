#ifndef PICOW_WIFI_H
#define PICOW_WIFI_H

#include <stdint.h>

#define WIFI_CONNECT_DEFAULT_TIMEOUT_MS 30000
#define WIFI_STATUS_SUCESS 0

#define WIFI_SSID_MAX_LENGTH 32
#define WIFI_SCAN_MAX_RESULTS 16
#define WIFI_SCAN_TIMEOUT_MS 10000

#ifdef __cplusplus
extern "C" {
#else
#include <stdbool.h>
#endif

typedef struct {
    const char* ssid;
    const char* password;  // WPA2/WPA3 passphrase (8-63 characters)
} wifi_network_t;

extern bool wifi_debug_prints;
extern bool wifi_connected;

int wifi_start(const char* wifi_ssid, const char* wifi_password, const char* hostname);
int wifi_start_timeout(const char* wifi_ssid, const char* wifi_password, const char* hostname, uint32_t wifi_connect_timeout_ms);
int wifi_stop(void);

// Connect to the best of several known networks: scans first, then tries the
// networks that were seen, strongest signal first, then any that weren't seen
// (hidden networks, or a scan that missed them), in list order. Each attempt
// waits up to per_network_timeout_ms.
// Safe to call again while connected (to roam or after the link drops): it
// leaves the current network without shutting the Wi-Fi chip down, so lwIP
// state, such as a running tcp_server/http_server, is kept.
// Returns WIFI_STATUS_SUCESS, 1 if the Wi-Fi chip failed to start, or 2 if no
// network could be joined.
int wifi_start_multi(const wifi_network_t* networks, unsigned int network_count,
                     const char* hostname, uint32_t per_network_timeout_ms);

// SSID of the network currently joined, or "" if not connected.
const char* wifi_connected_ssid(void);

// True while the station link is up (associated and has an IP address).
bool wifi_link_up(void);

// Returns RSSI in dBm when connected, 0 if not connected or unavailable
int32_t wifi_get_rssi(void);

#ifdef __cplusplus
};
#endif

#endif // PICOW_WIFI_H
