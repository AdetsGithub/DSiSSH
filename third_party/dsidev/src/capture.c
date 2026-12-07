/* SPDX-License-Identifier: MIT */
#include "ddev_nds.h"
#include <errno.h>
#include <nds.h>
#include <stdio.h>
#include <string.h>

/* Read supported 2D background state without remapping VRAM or changing the display.
 * These are reconstructed render snapshots, not LCD/camera photographs. */
static uint16_t sample(unsigned engine, unsigned bg, unsigned x, unsigned y) {
    uintptr_t registers = engine ? 0x04001000 : 0x04000000;
    volatile uint16_t *cnt = (volatile uint16_t *)(registers + 8);
    uint16_t control = cnt[bg];
    unsigned mode = (*(volatile uint32_t *)registers) & 7;
    uintptr_t base = engine ? 0x06200000 : 0x06000000;
    volatile uint16_t *palette = engine ? BG_PALETTE_SUB : BG_PALETTE;
    if (mode == 5 && bg >= 2) {
        /* Both applications use identity affine transforms and 256-wide bitmaps. */
        if ((control & 0x80) == 0)
            return 0;
        unsigned size = control >> 14;
        if (size != 1)
            return 0; /* 256x256 only; reject other bitmap dimensions. */
        uintptr_t bitmap = base + ((control >> 8) & 31) * 16384;
        if (control & 4)
            return ((volatile uint16_t *)bitmap)[y * 256 + x];
        unsigned index = ((volatile uint8_t *)bitmap)[y * 256 + x];
        return index ? (palette[index] | 0x8000) : 0;
    }
    if ((mode == 0) || (mode == 5 && bg < 2)) {
        unsigned size = control >> 14, width = (size & 1) ? 512 : 256,
                 height = (size & 2) ? 512 : 256;
        /* BG scroll registers are write-only. Use the SDK's 24.8 shadows,
         * including the keyboard's negative Y offset on the sub engine. */
        const BgState *state = &bgState[engine * 4 + bg];
        x = (x + (unsigned)(state->scrollX >> 8)) & (width - 1);
        y = (y + (unsigned)(state->scrollY >> 8)) & (height - 1);
        unsigned block = (x / 256) + (y / 256) * (width / 256);
        uintptr_t map = base + ((control >> 8) & 31) * 2048;
        uint16_t tile =
            ((volatile uint16_t *)map)[block * 1024 + (y % 256) / 8 * 32 + (x % 256) / 8];
        unsigned px = x & 7, py = y & 7;
        if (tile & 0x400)
            px = 7 - px;
        if (tile & 0x800)
            py = 7 - py;
        uintptr_t gfx = base + ((control >> 2) & 15) * 16384;
        unsigned index;
        if (control & 0x80)
            index = ((volatile uint8_t *)gfx)[(tile & 1023) * 64 + py * 8 + px];
        else {
            unsigned packed = ((volatile uint8_t *)gfx)[(tile & 1023) * 32 + py * 4 + px / 2];
            index = (packed >> (4 * (px & 1))) & 15;
            if (index)
                index += (tile >> 12) * 16;
        }
        return index ? (palette[index] | 0x8000) : 0;
    }
    return 0;
}
int ddev_nds_capture(const char *directory) {
    if (strlen(directory) > 200)
        return ENAMETOOLONG;
    uint16_t row[256];
    for (unsigned engine = 0; engine < 2; engine++) {
        char path[DDEV_PATH];
        snprintf(path, sizeof path, "%s/%s.rgb555", directory, engine ? "bottom" : "top");
        FILE *file = fopen(path, "wb");
        if (!file)
            return errno;
        uintptr_t registers = engine ? 0x04001000 : 0x04000000;
        uint32_t display = *(volatile uint32_t *)registers;
        volatile uint16_t *control = (volatile uint16_t *)(registers + 8);
        volatile uint16_t *palette = engine ? BG_PALETTE_SUB : BG_PALETTE;
        for (unsigned y = 0; y < 192; y++) {
            for (unsigned x = 0; x < 256; x++) {
                uint16_t color = palette[0];
                for (int priority = 3; priority >= 0; priority--)
                    for (int bg = 3; bg >= 0; bg--)
                        if ((display & (1U << (8 + bg))) &&
                            (control[bg] & 3) == (unsigned)priority) {
                            uint16_t pixel = sample(engine, bg, x, y);
                            if (pixel & 0x8000)
                                color = pixel;
                        }
                row[x] = color;
            }
            if (fwrite(row, sizeof row, 1, file) != 1) {
                fclose(file);
                return EIO;
            }
        }
        if (fclose(file))
            return EIO;
    }
    return 0;
}
