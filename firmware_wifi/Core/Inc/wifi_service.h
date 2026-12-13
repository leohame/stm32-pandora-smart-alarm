#ifndef WIFI_SERVICE_H
#define WIFI_SERVICE_H

#include <stdint.h>
#include <stdbool.h>

typedef enum {
    WIFI_STATE_INIT = 0,
    WIFI_STATE_AP_UP,
    WIFI_STATE_STA_CONNECTING,
    WIFI_STATE_STA_UP,
    WIFI_STATE_ERR
} WifiState_t;

void WifiService_Start(void);
void WifiService_ConnectSta(const char *ssid, const char *pass);
void WifiService_StartAp(void);
WifiState_t WifiService_GetState(void);
const char* WifiService_GetIpStr(void);
const char* WifiService_GetSsidStr(void);

#endif /* WIFI_SERVICE_H */
