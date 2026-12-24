#include <stdio.h>
#include <string.h>
#include <ctype.h>

#include "pico/stdlib.h"

#include "../filesystem/filesystem.h"
#include "../serial_console/serial_console.h"
#include "wifi_settings.h"

#define WIFI_SETTINGS_FILE "wifi_networks"

typedef struct {
    char ssid[WIFI_SSID_MAX_LENGTH + 1];        // "" = free slot
    char password[WIFI_SETTINGS_PASSWORD_MAX + 1];
} stored_network_t;

// All slots are written as one fixed-size record, so a shorter save can never
// leave stale bytes behind (filesystem's set_string does not truncate).
static stored_network_t stored[WIFI_SETTINGS_MAX_NETWORKS];
static bool changed = false;
static char pending_ssid[WIFI_SSID_MAX_LENGTH + 1] = "";

static void save_all(void)
{
    set_string(WIFI_SETTINGS_FILE, (const char*)stored, sizeof(stored));
    changed = true;
}

void wifi_settings_load(void)
{
    memset(stored, 0, sizeof(stored));
    stored_network_t loaded[WIFI_SETTINGS_MAX_NETWORKS];
    memset(loaded, 0, sizeof(loaded));
    int length = get_string(WIFI_SETTINGS_FILE, (char*)loaded, sizeof(loaded));
    if (length != (int)sizeof(loaded)) {
        return;  // nothing saved yet (or an unknown format): start empty
    }
    for (unsigned int i = 0; i < WIFI_SETTINGS_MAX_NETWORKS; i++) {
        loaded[i].ssid[WIFI_SSID_MAX_LENGTH] = '\0';
        loaded[i].password[WIFI_SETTINGS_PASSWORD_MAX] = '\0';
        stored[i] = loaded[i];
    }
}

unsigned int wifi_settings_networks(wifi_network_t* out, unsigned int max)
{
    unsigned int count = 0;
    for (unsigned int i = 0; i < WIFI_SETTINGS_MAX_NETWORKS && count < max; i++) {
        if (stored[i].ssid[0] != '\0') {
            out[count].ssid = stored[i].ssid;
            out[count].password = stored[i].password;
            count++;
        }
    }
    return count;
}

static int find_slot(const char* ssid)
{
    for (unsigned int i = 0; i < WIFI_SETTINGS_MAX_NETWORKS; i++) {
        if (stored[i].ssid[0] != '\0' && strcmp(stored[i].ssid, ssid) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static bool valid_ssid(const char* ssid)
{
    size_t length = strlen(ssid);
    return length > 0 && length <= WIFI_SSID_MAX_LENGTH;
}

static bool valid_password(const char* password)
{
    // Wi-Fi is joined with WPA2/WPA3 mixed PSK, which needs 8-63 characters.
    size_t length = strlen(password);
    return length >= 8 && length <= WIFI_SETTINGS_PASSWORD_MAX;
}

bool wifi_settings_add(const char* ssid, const char* password)
{
    if (!valid_ssid(ssid) || !valid_password(password)) {
        return false;
    }
    int slot = find_slot(ssid);
    if (slot < 0) {
        for (unsigned int i = 0; i < WIFI_SETTINGS_MAX_NETWORKS; i++) {
            if (stored[i].ssid[0] == '\0') {
                slot = (int)i;
                break;
            }
        }
    }
    if (slot < 0) {
        return false;
    }
    memset(&stored[slot], 0, sizeof(stored[slot]));
    strcpy(stored[slot].ssid, ssid);
    strcpy(stored[slot].password, password);
    save_all();
    return true;
}

bool wifi_settings_remove(const char* ssid)
{
    int slot = find_slot(ssid);
    if (slot < 0) {
        return false;
    }
    memset(&stored[slot], 0, sizeof(stored[slot]));
    save_all();
    return true;
}

bool wifi_settings_take_changed(void)
{
    bool was_changed = changed;
    changed = false;
    return was_changed;
}

// ---------------------------------------------------------------------------
// Serial commands
// ---------------------------------------------------------------------------

// Text after the command name (everything after the first space, so SSIDs and
// passwords may contain spaces), with trailing whitespace removed.
static const char* command_argument(void)
{
    static char argument[INPUT_BUFFER_SIZE];
    argument[0] = '\0';
    const char* space = strchr(recive_buffer, COMMAND_DELIMITER_CHAR);
    if (space != NULL) {
        strncpy(argument, space + 1, sizeof(argument) - 1);
        argument[sizeof(argument) - 1] = '\0';
        size_t length = strlen(argument);
        while (length > 0 && isspace((unsigned char)argument[length - 1])) {
            argument[--length] = '\0';
        }
    }
    return argument;
}

static void run_wifi_networks_command(void)
{
    unsigned int shown = 0;
    for (unsigned int i = 0; i < WIFI_SETTINGS_MAX_NETWORKS; i++) {
        if (stored[i].ssid[0] == '\0') {
            continue;
        }
        bool connected = wifi_connected && strcmp(wifi_connected_ssid(), stored[i].ssid) == 0;
        if (connected) {
            printf("%u. \"%s\" (connected, %ld dBm)\n", ++shown, stored[i].ssid, (long)wifi_get_rssi());
        } else {
            printf("%u. \"%s\"\n", ++shown, stored[i].ssid);
        }
    }
    if (shown == 0) {
        printf("No saved Wi-Fi networks. Add one with: add_wifi <ssid>\n");
    } else {
        printf("%u of %d saved.\n", shown, WIFI_SETTINGS_MAX_NETWORKS);
    }
}

static void run_add_wifi_command(void)
{
    const char* ssid = command_argument();
    if (!valid_ssid(ssid)) {
        printf("Usage: add_wifi <ssid>  (1-%d characters)\n", WIFI_SSID_MAX_LENGTH);
        return;
    }
    if (find_slot(ssid) < 0) {
        wifi_network_t list[WIFI_SETTINGS_MAX_NETWORKS];
        if (wifi_settings_networks(list, WIFI_SETTINGS_MAX_NETWORKS) >= WIFI_SETTINGS_MAX_NETWORKS) {
            printf("All %d slots are used. Remove one first with: remove_wifi <ssid>\n", WIFI_SETTINGS_MAX_NETWORKS);
            return;
        }
    }
    strcpy(pending_ssid, ssid);
    printf("Now send: set_wifi_password <password>  (for \"%s\")\n", pending_ssid);
}

static void run_set_wifi_password_command(void)
{
    const char* password = command_argument();
    if (pending_ssid[0] == '\0') {
        printf("First choose the network with: add_wifi <ssid>\n");
        return;
    }
    if (!valid_password(password)) {
        printf("Usage: set_wifi_password <password>  (8-%d characters)\n", WIFI_SETTINGS_PASSWORD_MAX);
        return;
    }
    if (!wifi_settings_add(pending_ssid, password)) {
        printf("Could not save \"%s\".\n", pending_ssid);
        return;
    }
    printf("Saved \"%s\".\n", pending_ssid);
    pending_ssid[0] = '\0';
}

static void run_remove_wifi_command(void)
{
    const char* ssid = command_argument();
    if (wifi_settings_remove(ssid)) {
        printf("Removed \"%s\".\n", ssid);
    } else {
        printf("\"%s\" is not saved. See: wifi_networks\n", ssid);
    }
}

void wifi_settings_register_commands(void)
{
    add_command("wifi_networks", "wifi_networks - list saved Wi-Fi networks.", run_wifi_networks_command);
    add_command("add_wifi", "add_wifi <ssid> - add or change a Wi-Fi network (then set_wifi_password).", run_add_wifi_command);
    add_command("set_wifi_password", "set_wifi_password <password> - save the network chosen with add_wifi.", run_set_wifi_password_command);
    add_command("remove_wifi", "remove_wifi <ssid> - forget a saved Wi-Fi network.", run_remove_wifi_command);
}
