#pragma once
#include <Arduino.h>

#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
struct WifiProfile {
  String ssid;
  String password;
  String username;
  String identity;
  String caCert;
  bool enterprise = false;
};

enum class WifiConnectionState { Idle, Connecting, Connected, Failed };

void loadWifiConfig();
bool beginWifi();
void updateWifiConnection();
WifiConnectionState wifiConnectionState();
String wifiSsid();
bool wifiIsEnterprise();
WifiProfile currentWifiProfile();
void setWifiProfile(const WifiProfile &profile);
bool wifiProfileIsEmpty();
void saveWifiProfile();
void clearSavedWifiProfile();
void setWifiApplyRequested();
bool takeWifiApplyRequest();
void setWifiScanRequested();
bool wifiScanRequestPending();
void clearWifiScanRequest();
#endif
