/* BlocksDS 2.0.1's DSWiFi update thread explicitly requests priority 32.
 * Keep that packet worker at the application's priority so an always-ready
 * stream of radio events cannot starve input, deadlines or lwIP (priority 0).
 * Higher-priority system FIFO threads and explicit low-priority jobs are left
 * untouched. This workaround is specific to the pinned SDK. */
#include <nds/cothread.h>
int __real_cothread_set_priority(cothread_t thread, int8_t priority);
int __wrap_cothread_set_priority(cothread_t thread, int8_t priority) {
    return __real_cothread_set_priority(thread, priority == 32 ? 0 : priority);
}
