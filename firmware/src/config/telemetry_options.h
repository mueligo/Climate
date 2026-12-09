#pragma once
// Supplemental defaults preserve compatibility with an existing private header.
#if __has_include("telemetry_secrets.h")
#include "telemetry_secrets.h"
#else
#include "telemetry_secrets.example.h"
#endif
#ifndef DEVICE_ID
#define DEVICE_ID "esp32-climate-001"
#endif
#ifndef ALLOW_HTTP
#define ALLOW_HTTP 0
#endif
#ifndef ROOT_CA
#define ROOT_CA ""
#endif
#ifndef OTA_ENABLED
#define OTA_ENABLED 0
#endif
#ifndef OTA_URL
#define OTA_URL ""
#endif
#ifndef OTA_TOKEN
#define OTA_TOKEN ""
#endif
#ifndef OTA_ROOT_CA
#define OTA_ROOT_CA ""
#endif
