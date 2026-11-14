#include <nds/cothread.h>
int __real_cothread_set_priority(cothread_t thread, int8_t priority);
int __wrap_cothread_set_priority(cothread_t thread, int8_t priority) {
    return __real_cothread_set_priority(thread, priority);
}
