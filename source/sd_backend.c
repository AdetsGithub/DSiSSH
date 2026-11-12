/* This application uses the DSi's native SD slot exclusively. TWiLight may
 * patch the DLDI stub in RAM with its legacy storage driver. fatInitDefault()
 * otherwise probes that driver AFTER mounting sd:, even though it isn't
 * needed. Never invoke that extra driver (or its IRQ/FIFO protocol).
 * Linker wrapping keeps this policy out of the vendored SDK. */
#include <nds/disc_io.h>
#include <stddef.h>
const DISC_INTERFACE *__wrap_dldiGetInternal(void) {
    return NULL;
}
