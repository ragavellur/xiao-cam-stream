#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <Arduino.h>
#include <WiFi.h>
#include <DNSServer.h>
#include "config.h"

void wifiStartAP();
void wifiStartScan();
String wifiGetScanResults();
bool wifiConnectSTA(const char* ssid, const char* pass);
void wifiDisconnect();
bool wifiIsConnected();
IPAddress wifiGetIP();
void wifiStopAP();
void wifiHandleDNS();

#endif
