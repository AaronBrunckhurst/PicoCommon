#ifndef PICOW_WIFI_SETTINGS_H
#define PICOW_WIFI_SETTINGS_H

// Saved Wi-Fi networks, stored in the filesystem module and editable over the
// serial console. Optional: link it only if the project uses filesystem,
// serial_console and http_server.
//
// Typical use:
//   init_filesystem();
//   wifi_settings_load();
//   wifi_settings_register_commands();
//   wifi_network_t networks[WIFI_SETTINGS_MAX_NETWORKS];
//   unsigned int n = wifi_settings_networks(networks, WIFI_SETTINGS_MAX_NETWORKS);
//   wifi_start_multi(networks, n, hostname, 10000);
//
// Serial commands:
//   wifi_networks                  list saved networks
//   add_wifi <ssid>                start adding (or changing) a network...
//   set_wifi_password <password>   ...and save it with this password
//   remove_wifi <ssid>             forget a network

#include "../http_server/wifi.h"

#define WIFI_SETTINGS_MAX_NETWORKS 3
#define WIFI_SETTINGS_PASSWORD_MAX 63

#ifdef __cplusplus
extern "C" {
#else
#include <stdbool.h>
#endif

// Load saved networks from the filesystem. Call after init_filesystem().
void wifi_settings_load(void);

// Fill out with the saved networks (pointers stay valid until the next change).
// Returns how many were written.
unsigned int wifi_settings_networks(wifi_network_t* out, unsigned int max);

// Save a network, or update its password if the SSID is already saved.
// Returns false if the SSID or password is invalid or all slots are used.
bool wifi_settings_add(const char* ssid, const char* password);

// Forget a saved network. Returns false if it wasn't saved.
bool wifi_settings_remove(const char* ssid);

// True once after the saved networks change (so the app can reconnect).
bool wifi_settings_take_changed(void);

// Register the serial commands listed above.
void wifi_settings_register_commands(void);

#ifdef __cplusplus
}
#endif

#endif // PICOW_WIFI_SETTINGS_H
