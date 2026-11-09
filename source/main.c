#include <nds.h>
#include <dswifi9.h>
#include <stdio.h>
#include <libssh2.h>
int main(void) {
    consoleDemoInit();
    printf("DSiSSH\nConnecting to saved Wi-Fi...\n");
    if (!isDSiMode()) printf("Warning: running in DS mode\n");
    if (Wifi_InitDefault(WFC_CONNECT | WIFI_ATTEMPT_DSI_MODE))
        printf("Wi-Fi ready. SSH %s\n", libssh2_version(0));
    else printf("Wi-Fi connection failed\n");
    while (1) { swiWaitForVBlank(); scanKeys(); if (keysDown() & KEY_START) break; }
    return 0;
}
