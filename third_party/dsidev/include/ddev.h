/* SPDX-License-Identifier: MIT */
#ifndef DDEV_H
#define DDEV_H
#include "ddev_crypto.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
#define DDEV_MAX 8192
#define DDEV_PATH 240
#define DDEV_CHUNK 4096
/* All wire integers are unsigned big endian; errors use positive errno values. */
enum {
    DDEV_PING,
    DDEV_BEGIN,
    DDEV_CHUNK_WRITE,
    DDEV_FINISH,
    DDEV_READ,
    DDEV_LIST,
    DDEV_DELETE,
    DDEV_MKDIR,
    DDEV_LAUNCH,
    DDEV_TEST,
    DDEV_INPUT,
    DDEV_CAPTURE,
    DDEV_RETURN
};
typedef struct {
    /* Hooks never receive secrets or arbitrary shell commands. */
    int (*launch)(const char *path);
    int (*test)(const char *name, char *result, size_t capacity);
    int (*capture)(const char *directory);
    int (*idle)(void); /* Optional: deny launch/test while an ordinary command is active. */
} DdevHooks;
typedef struct {
    char root[DDEV_PATH], target[DDEV_PATH], temporary[DDEV_PATH];
    FILE *writer;
    uint32_t expected, offset;
    uint8_t digest[32];
    DdevSha sha;
    DdevHooks hooks;
    uint32_t held, frames, previous;
    unsigned x, y;
    int testing;
    char launch_path[DDEV_PATH];
} Ddev;
int ddev_init(Ddev *d, const char *root, const DdevHooks *hooks);
void ddev_close(Ddev *d);
int ddev_path(Ddev *d, const char *relative, char out[DDEV_PATH]);
/* Command consists of opcode followed by its bounded binary arguments. */
int ddev_execute(Ddev *d, const uint8_t *command, size_t length, uint8_t *out, size_t *out_length);
void ddev_input_frame(Ddev *d, unsigned *held, unsigned *pressed, unsigned *x, unsigned *y);
#ifdef __cplusplus
}
#endif
#endif
