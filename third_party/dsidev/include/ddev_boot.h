/* SPDX-License-Identifier: MIT */
#ifndef DDEV_BOOT_H
#define DDEV_BOOT_H
#include <stddef.h>
#include <stdint.h>
/* Internal journal is outside the remotely writable workspace. */
int ddev_boot_nonce(const uint8_t key[32], uint8_t nonce[16]);
int ddev_boot_pending(const char *path);
int ddev_boot_ready(const char *path);
int ddev_boot_recover(char *path, size_t capacity);
#endif
