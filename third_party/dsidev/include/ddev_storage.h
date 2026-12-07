/* SPDX-License-Identifier: MIT */
#ifndef DDEV_STORAGE_H
#define DDEV_STORAGE_H
/* Recoverable replacement for FatFs, which cannot rename over an existing file.
 * Returns positive errno; recovery retains the old file if activation failed. */
int ddev_replace(const char *temporary, const char *target);
int ddev_restore(const char *target);
#endif
