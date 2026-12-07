/* SPDX-License-Identifier: MIT. Linked GPL loader makes development ROM GPL-2.0-or-later. */
#include "ddev_boot.h"
#include "ddev_nds.h"
#include "nds_loader_arm9.h"
#include <dswifi9.h>
#include <errno.h>
#include <nds.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int ddev_nds_launch(const char *path) {
    if (strncmp(path, "sd:/DSiDev/work/", 15))
        return EACCES;
    /* Reject truncated/malformed ROMs before disabling hardware or interrupts. */
    FILE *f = fopen(path, "rb");
    if (!f)
        return errno;
    uint8_t header[512];
    size_t n = fread(header, 1, sizeof header, f);
    if (fseek(f, 0, SEEK_END)) {
        fclose(f);
        return EIO;
    }
    long size = ftell(f);
    fclose(f);
    if (n != sizeof header || size < 512)
        return EINVAL;
    for (unsigned offset = 0x20; offset <= 0x30; offset += 0x10) {
        uint32_t start = (uint32_t)header[offset] | (uint32_t)header[offset + 1] << 8 |
                         (uint32_t)header[offset + 2] << 16 | (uint32_t)header[offset + 3] << 24;
        unsigned at = offset + 12;
        uint32_t length = (uint32_t)header[at] | (uint32_t)header[at + 1] << 8 |
                          (uint32_t)header[at + 2] << 16 | (uint32_t)header[at + 3] << 24;
        if (!length || start < 512 || start > (uint32_t)size || length > (uint32_t)size - start)
            return EINVAL;
    }
    int journal = ddev_boot_pending(path);
    if (journal)
        return journal;
    const char *args[] = {path, "--dsidev", NULL};
    /* The network has acknowledged the launch request; no transfer is active now. */
    /* Keep agent configuration intact if the loader returns an error. */
    Wifi_DisconnectAP();
    Wifi_DisableWifi();
    cothread_yield_irq(IRQ_VBLANK);
    cothread_yield_irq(IRQ_VBLANK);
    int result = runNdsFile(path, 2, args);
    if (result)
        Wifi_InitDefault(INIT_ONLY | WIFI_ATTEMPT_DSI_MODE);
    return result ? EIO : 0;
}
