#pragma once

// Optional untracked local settings; keep Wi-Fi and broker secrets out of git.
#if __has_include("config.local.h")
#include "config.local.h"
#endif

#include <Arduino.h>

#if defined(DEVICE_ROLE_SENSOR) && DEVICE_ROLE_SENSOR && defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
#error "A gateway cannot also be a sensor node."
#elif (!defined(DEVICE_ROLE_SENSOR) || !DEVICE_ROLE_SENSOR) && \
      (!defined(DEVICE_ROLE_RELAY) || !DEVICE_ROLE_RELAY) && \
      (!defined(DEVICE_ROLE_GATEWAY) || !DEVICE_ROLE_GATEWAY)
#error "Build one of the gateway-* or sensor-relay-* environments for esp32c3 or esp32classic."
#endif

#define FW_VERSION "0.3.0"

#ifndef NODE_ID
#define NODE_ID ""
#endif

#ifndef ESPNOW_CHANNEL
#define ESPNOW_CHANNEL 1
#endif
#ifndef ESPNOW_TTL
#define ESPNOW_TTL 3
#endif
#ifndef ESPNOW_ENABLE_RELAY
#define ESPNOW_ENABLE_RELAY 1
#endif
#ifndef SAMPLE_INTERVAL_S
#define SAMPLE_INTERVAL_S 30
#endif
#ifndef SYNC_BEACON_INTERVAL_MS
#define SYNC_BEACON_INTERVAL_MS 1000
#endif
#ifndef NODE_ACTIVE_WINDOW_MS
#define NODE_ACTIVE_WINDOW_MS 3000
#endif
#ifndef NODE_DEEP_SLEEP
#define NODE_DEEP_SLEEP 1
#endif

// ESP32-C3 I2C uses the requested SDA GPIO10 / SCL GPIO9 pairing. Classic
// ESP32 uses SDA GPIO21 / SCL GPIO22. Verify the actual board revision and
// wiring before use; GPIO8 remains available for the status LED.
#ifndef I2C_SDA_PIN
#if defined(CONFIG_IDF_TARGET_ESP32C3)
#define I2C_SDA_PIN 10
#else
#define I2C_SDA_PIN 21
#endif
#endif
#ifndef I2C_SCL_PIN
#if defined(CONFIG_IDF_TARGET_ESP32C3)
#define I2C_SCL_PIN 9
#else
#define I2C_SCL_PIN 22
#endif
#endif
#ifndef STATUS_LED_PIN
#define STATUS_LED_PIN 8
#endif
#ifndef STATUS_LED_ACTIVE_HIGH
#define STATUS_LED_ACTIVE_HIGH 0
#endif
#ifndef BH1750_I2C_ADDRESS
#define BH1750_I2C_ADDRESS 0x23
#endif
#ifndef OLED_I2C_ADDRESS
#define OLED_I2C_ADDRESS 0x3C
#endif

// ESP32-C3 measurements: battery voltage GPIO0, solar voltage GPIO1, and the
// two thermistors GPIO2/GPIO3. GPIO2 is a C3 strapping pin; verify the divider
// does not hold it at an invalid boot level.
#ifndef SOLAR_VOLTAGE_ADC_PIN
#if defined(CONFIG_IDF_TARGET_ESP32C3)
#define SOLAR_VOLTAGE_ADC_PIN 1
#else
#define SOLAR_VOLTAGE_ADC_PIN 35
#endif
#endif
#ifndef BATTERY_ADC_PIN
#if defined(CONFIG_IDF_TARGET_ESP32C3)
#define BATTERY_ADC_PIN 0
#else
#define BATTERY_ADC_PIN 34
#endif
#endif
#ifndef NTC_ADC_PIN
#if defined(CONFIG_IDF_TARGET_ESP32C3)
#define NTC_ADC_PIN 2
#else
#define NTC_ADC_PIN 32
#endif
#endif
#ifndef PANEL_NTC_ADC_PIN
#if defined(CONFIG_IDF_TARGET_ESP32C3)
#define PANEL_NTC_ADC_PIN 3
#else
#define PANEL_NTC_ADC_PIN 33
#endif
#endif
#ifndef ADC_SAMPLES
#define ADC_SAMPLES 8
#endif
#ifndef ADC_REFERENCE_MV
#define ADC_REFERENCE_MV 3300.0f
#endif

// NTC assumptions: fixed resistor to 3V3, thermistor to GND.
#ifndef NTC_SERIES_OHM
#define NTC_SERIES_OHM 10000.0f
#endif
#ifndef NTC_NOMINAL_OHM
#define NTC_NOMINAL_OHM 10000.0f
#endif
#ifndef NTC_NOMINAL_TEMP_C
#define NTC_NOMINAL_TEMP_C 25.0f
#endif
#ifndef NTC_BETA
#define NTC_BETA 3950.0f
#endif

// NTC_ADC_PIN measures battery temperature; PANEL_NTC_ADC_PIN measures
// solar-panel temperature using the same NTC_* calibration constants.
#ifndef FEATURE_BATTERY_SENSE
#define FEATURE_BATTERY_SENSE 1
#endif
#ifndef FEATURE_OLED
#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
#define FEATURE_OLED 1
#else
#define FEATURE_OLED 0
#endif
#endif
#ifndef BATTERY_DIVIDER_RATIO
#define BATTERY_DIVIDER_RATIO 2.0f
#endif
#ifndef BATTERY_MAX_VOLTAGE
#define BATTERY_MAX_VOLTAGE 6.0f
#endif
#ifndef SOLAR_DIVIDER_RATIO
#define SOLAR_DIVIDER_RATIO 2.0f
#endif
// Readings at/above this ADC voltage are discarded, not clipped. With the
// requested 10k/10k panel divider, verify panel Voc remains below this range.
#ifndef VOLTAGE_ADC_SAFE_MAX_MV
#define VOLTAGE_ADC_SAFE_MAX_MV 2800
#endif
#ifndef SOLAR_MAX_VOLTAGE
#define SOLAR_MAX_VOLTAGE 6.0f
#endif

// Solar charger settings are not used to configure hardware. Values are
// reported only as design assumptions; verify TP4056/solar compatibility.
#ifndef SOLAR_PANEL_RATED_VOLTAGE
#define SOLAR_PANEL_RATED_VOLTAGE 5.0f
#endif
#ifndef SOLAR_PANEL_RATED_POWER_W
#define SOLAR_PANEL_RATED_POWER_W 1.0f
#endif

#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif
// Set to 1 for any WPA2-Enterprise (PEAP/MSCHAPv2) SSID, not just eduroam.
#ifndef WIFI_ENTERPRISE
#define WIFI_ENTERPRISE 0
#endif
#ifndef EDUROAM_USERNAME
#define EDUROAM_USERNAME ""
#endif
#ifndef EDUROAM_IDENTITY
#define EDUROAM_IDENTITY EDUROAM_USERNAME
#endif
#ifndef EDUROAM_PASSWORD
#define EDUROAM_PASSWORD ""
#endif
#ifndef EDUROAM_CA_CERT
#define EDUROAM_CA_CERT ""
#endif
#ifndef WIFI_CONFIG_NAMESPACE
#define WIFI_CONFIG_NAMESPACE "wifi"
#endif
#ifndef WIFI_CONFIG_SSID_KEY
#define WIFI_CONFIG_SSID_KEY "ssid"
#endif
#ifndef WIFI_CONFIG_PASSWORD_KEY
#define WIFI_CONFIG_PASSWORD_KEY "password"
#endif
#ifndef WIFI_CONFIG_USERNAME_KEY
#define WIFI_CONFIG_USERNAME_KEY "username"
#endif
#ifndef WIFI_CONFIG_IDENTITY_KEY
#define WIFI_CONFIG_IDENTITY_KEY "identity"
#endif
#ifndef WIFI_CONFIG_CA_CERT_KEY
#define WIFI_CONFIG_CA_CERT_KEY "ca_cert"
#endif
#ifndef WIFI_CONFIG_ENTERPRISE_KEY
#define WIFI_CONFIG_ENTERPRISE_KEY "enterprise"
#endif
#ifndef RTC_TIME_VALID
#define RTC_TIME_VALID 1700000000LL
#endif
#ifndef TIME_SYNC_TIMEOUT_MS
#define TIME_SYNC_TIMEOUT_MS 30000UL
#endif
#ifndef OTA_MANIFEST_URL
#if CONFIG_IDF_TARGET_ESP32C3
#define OTA_MANIFEST_URL "https://nurutomo.github.io/mini-project-magang/firmware/gateway-esp32c3/manifest.json"
#else
#define OTA_MANIFEST_URL "https://nurutomo.github.io/mini-project-magang/firmware/gateway-esp32classic/manifest.json"
#endif
#endif
// Empty = validate against the ESP-IDF built-in root CA bundle (no PEM to maintain).
// Set a PEM here only to pin a specific CA.
#ifndef OTA_ROOT_CA
#define OTA_ROOT_CA ""
#endif
// Default public endpoint: wss://broker.emqx.io:8084/mqtt
#ifndef MQTT_HOST
#define MQTT_HOST "broker.emqx.io"
#endif
#ifndef MQTT_PORT
#define MQTT_PORT 8084
#endif
#ifndef MQTT_CONFIG_NAMESPACE
#define MQTT_CONFIG_NAMESPACE "mqtt"
#endif
#ifndef MQTT_CONFIG_HOST_KEY
#define MQTT_CONFIG_HOST_KEY "host"
#endif
#ifndef MQTT_CONFIG_PORT_KEY
#define MQTT_CONFIG_PORT_KEY "port"
#endif
#ifndef MQTT_CONFIG_TOPIC_KEY
#define MQTT_CONFIG_TOPIC_KEY "topic"
#endif
#ifndef MQTT_CONFIG_USER_KEY
#define MQTT_CONFIG_USER_KEY "user"
#endif
#ifndef MQTT_CONFIG_PASSWORD_KEY
#define MQTT_CONFIG_PASSWORD_KEY "password"
#endif
#ifndef MQTT_USER
#define MQTT_USER ""
#endif
#ifndef MQTT_PASSWORD
#define MQTT_PASSWORD ""
#endif
#ifndef MQTT_TOPIC_PREFIX
#define MQTT_TOPIC_PREFIX "unesa/ussc/sensor"
#endif
#ifndef MQTT_CLIENT_ID
#define MQTT_CLIENT_ID ""
#endif
// 0 = MQTT TCP via PubSubClient; 1 = MQTT over WebSocket (WSS by default).
#ifndef MQTT_USE_WEBSOCKET
#define MQTT_USE_WEBSOCKET 1
#endif
#ifndef MQTT_WS_TLS
#define MQTT_WS_TLS 1
#endif
#ifndef MQTT_WS_PATH
#define MQTT_WS_PATH "/mqtt"
#endif
#ifndef MQTT_CONFIG_WS_KEY
#define MQTT_CONFIG_WS_KEY "ws"
#endif
#ifndef MQTT_CONFIG_TLS_KEY
#define MQTT_CONFIG_TLS_KEY "tls"
#endif
#ifndef MQTT_CONFIG_PATH_KEY
#define MQTT_CONFIG_PATH_KEY "path"
#endif
#ifndef NTP_SERVER_1
#define NTP_SERVER_1 "pool.ntp.org"
#endif
#ifndef NTP_SERVER_2
#define NTP_SERVER_2 "time.google.com"
#endif
#ifndef GATEWAY_QUEUE_SIZE
#define GATEWAY_QUEUE_SIZE 32
#endif
#ifndef GATEWAY_DEDUP_SIZE
#define GATEWAY_DEDUP_SIZE 32
#endif
#ifndef RELAY_DEDUP_SIZE
#define RELAY_DEDUP_SIZE 32
#endif
#ifndef RELAY_JITTER_MS
#define RELAY_JITTER_MS 120
#endif
// Broadcast ESP-NOW has no retransmission, so relays repeat each frame.
#ifndef RELAY_FORWARD_REPEATS
#define RELAY_FORWARD_REPEATS 2
#endif
#ifndef RELAY_FORWARD_GAP_MS
#define RELAY_FORWARD_GAP_MS 25
#endif
#ifndef RELAY_FRAME_GAP_MS
#define RELAY_FRAME_GAP_MS 30
#endif
#ifndef RELAY_SEND_TIMEOUT_MS
#define RELAY_SEND_TIMEOUT_MS 50
#endif
#ifndef RELAY_SEND_ATTEMPTS
#define RELAY_SEND_ATTEMPTS 3
#endif
#ifndef RELAY_RETRY_BACKOFF_MS
#define RELAY_RETRY_BACKOFF_MS 50
#endif
// Sensor samples stay queued until the gateway ACKs them.
#ifndef SENSOR_TX_TIMEOUT_MS
#define SENSOR_TX_TIMEOUT_MS 80
#endif
#ifndef ACK_WAIT_MS
#define ACK_WAIT_MS 900
#endif
#ifndef BULK_SEND_GAP_MS
#define BULK_SEND_GAP_MS 5
#endif
#ifndef UNSENT_SAMPLE_CAPACITY
#define UNSENT_SAMPLE_CAPACITY 16
#endif
