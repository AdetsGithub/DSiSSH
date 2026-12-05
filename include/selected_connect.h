/* MIT, DSiWiFi. SDK adapter shared with DSiSSH. */
#ifndef DSIWIFI_SELECTED_CONNECT_H
#define DSIWIFI_SELECTED_CONNECT_H
#include "selected_network.h"
#include <dswifi9.h>
/* Match security before handing the SDK a BSSID. Its SSID-only connection
 * routine otherwise chooses the first matching name regardless of security. */
static inline int wn_connect_start(const WifiProfile *p, uint32_t (*now)(void *),
                                   int (*wait)(void *), void *context) {
    if (!wn_valid(p))
        return -1;
    Wifi_DisconnectAP();
    Wifi_SetIP(0, 0, 0, 0, 0);
    Wifi_ScanMode();
    uint32_t start = now(context);
    while (now(context) - start < 10000) {
        if (wait(context))
            return -2;
        int count = Wifi_GetNumAP();
        Wifi_AccessPoint best = {0};
        int found = 0;
        for (int i = 0; i < count; i++) {
            Wifi_AccessPoint ap;
            if (Wifi_GetAPData(i, &ap) != WIFI_RETURN_OK || !ap.rssi ||
                !(ap.flags & WFLAG_APDATA_COMPATIBLE) || ap.ssid_len != p->ssid_len ||
                memcmp(ap.ssid, p->ssid, p->ssid_len))
                continue;
            int match = p->secure
                            ? ap.security_type == AP_SECURITY_WPA2 && ap.auth_type == AP_AUTH_PSK &&
                                  ap.pair_crypt_type == AP_CRYPT_AES
                            : ap.security_type == AP_SECURITY_OPEN;
            if (match && (!found || ap.rssi > best.rssi)) {
                best = ap;
                found = 1;
            }
        }
        if (found)
            return Wifi_ConnectSecureAP(&best, p->secure ? p->key : NULL, strlen(p->key));
    }
    return -1;
}
#endif
