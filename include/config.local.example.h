#pragma once

// Copy to include/config.local.h; the local copy is ignored by git.
#define WIFI_SSID "GANTI-DENGAN-SSID"
#define WIFI_PASSWORD "GANTI-DENGAN-PASSWORD"

// Eduroam uses WPA2-Enterprise (PEAP/MSCHAPv2), not a personal Wi-Fi PSK.
// When WIFI_SSID is exactly "eduroam", set these to your institution credentials.
// Configure identity as required by your institution; often same as username.
// Alternatively, connect to serial at 115200 and run:
//   wifi set eduroam <username> <password> [identity]
//   wifi ca <PEM certificate on one line>
//   wifi save
// For WPA2-PSK use: wifi set <ssid> <password>, then wifi save.
// Quote any field containing spaces, e.g. wifi set "Home Network" "secret phrase".
#define EDUROAM_USERNAME "nama.pengguna@institusi.ac.id"
#define EDUROAM_IDENTITY EDUROAM_USERNAME
#define EDUROAM_PASSWORD "GANTI-DENGAN-PASSWORD"
// If your institution requires server certificate validation, insert its CA PEM here.
// Obtain the correct CA from campus IT; do not disable certificate validation as a shortcut.
#define EDUROAM_CA_CERT ""
// OTA is gateway-only. Defaults to the Pages firmware index and the ESP-IDF
// built-in root CA bundle; set OTA_ROOT_CA only to pin a specific CA PEM.
// #define OTA_MANIFEST_URL "https://nurutomo.github.io/mini-project-magang/firmware/gateway-esp32c3/manifest.json"
// #define OTA_ROOT_CA ""

#define MQTT_HOST "test.mosquitto.org"
#define MQTT_PORT 1883
#define MQTT_USER ""
#define MQTT_PASSWORD ""
// MQTT over WebSocket (broker seperti hint-lab.id: WSS port 443, path /mqtt).
// Port tetap memakai MQTT_PORT di atas.
// #define MQTT_USE_WEBSOCKET 1
// #define MQTT_WS_TLS 1
// #define MQTT_WS_PATH "/mqtt"

// Must match the 2.4 GHz Wi-Fi AP channel used by the gateway.
#define ESPNOW_CHANNEL 6

// BH1750 I2C address is usually 0x23 (ADDR low) or 0x5C (ADDR high).
#define BH1750_I2C_ADDRESS 0x23

// Both voltage inputs use a 10k/10k divider in the proposed C3 wiring.
// Verify the measured battery and solar open-circuit voltage stays within the
// configured ADC-safe range (VOLTAGE_ADC_SAFE_MAX_MV / SOLAR_MAX_VOLTAGE).
#define BATTERY_DIVIDER_RATIO 2.0f
#define SOLAR_DIVIDER_RATIO 2.0f
#define SOLAR_PANEL_RATED_VOLTAGE 5.0f
#define SOLAR_PANEL_RATED_POWER_W 1.0f

// Both NTCs (battery and solar panel) use these thermistor constants.
// Verify against the thermistor datasheet.
#define NTC_BETA 3950.0f

// Keep awake while testing. Deep sleep resets ESP-NOW every sample interval.
#define NODE_DEEP_SLEEP 0
