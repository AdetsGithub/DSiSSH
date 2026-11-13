/* Deliberately broken legacy driver, to reproduce an IRQ-off startup hang. */
#include <nds.h>
#include <nds/disc_io.h>
static bool startup(void) {
    enterCriticalSection();
    for (;;)
        __asm__ volatile("nop");
}
static bool inserted(void) {
    return true;
}
static bool read_sectors(sec_t s, sec_t n, void *b) {
    (void)s;
    (void)n;
    (void)b;
    return false;
}
static bool write_sectors(sec_t s, sec_t n, const void *b) {
    (void)s;
    (void)n;
    (void)b;
    return false;
}
static bool stop(void) {
    return true;
}
static const DISC_INTERFACE legacy = {.ioType = 1,
                                      .features = FEATURE_MEDIUM_CANREAD,
                                      .startup = startup,
                                      .isInserted = inserted,
                                      .readSectors = read_sectors,
                                      .writeSectors = write_sectors,
                                      .clearStatus = stop,
                                      .shutdown = stop};
const DISC_INTERFACE *__wrap_dldiGetInternal(void) {
    return &legacy;
}
