#pragma once

// Copy this file to telemetry_secrets.h and replace the values.
// telemetry_secrets.h is ignored by Git and must never contain production secrets in commits.
//
// Physical ESP32 on the same Wi-Fi network:
// #define WIFI_SSID "your-wifi-name"
// #define WIFI_PASSWORD "your-wifi-password"
// #define API_URL "http://192.168.1.11:3000/api/v1/telemetry"
//
// Wokwi simulator with a running Private Wokwi IoT Gateway:
// #define WIFI_SSID "Wokwi-GUEST"
// #define WIFI_PASSWORD ""
// #define API_URL "http://host.wokwi.internal:3000/api/v1/telemetry"
//
// The Wokwi Public Gateway cannot access the API running on your localhost.
// Local HTTP requires an explicit development opt-in in your private header:
// #define ALLOW_HTTP 1
// Production default is 0. HTTPS requires the correct server root CA PEM:
// #define ROOT_CA R"PEM(-----BEGIN CERTIFICATE-----
// ... issuer root certificate ...
// -----END CERTIFICATE-----)PEM"
// #define DEVICE_ID "esp32-climate-001"
//
// Optional maintenance OTA, disabled by default. The URL must be trusted HTTPS,
// have Content-Length, use no redirect, and serve an image fitting the OTA slot.
// OTA is started only by serial OTA <64-character SHA256> from a trusted operator.
// #define OTA_ENABLED 1
// #define OTA_URL "https://firmware.example.com/climate.bin"
// #define OTA_ROOT_CA R"PEM(...real issuer root PEM...)PEM"
// #define OTA_TOKEN "separate-optional-maintenance-token"
// Never reuse API_KEY as the maintenance token.

#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif
#ifndef API_URL
#define API_URL ""
#endif
#ifndef API_KEY
#define API_KEY "local-development-device-key"
#endif
