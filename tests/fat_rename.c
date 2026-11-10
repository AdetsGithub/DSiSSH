/* Emulate FatFs's refusal to overwrite an existing destination on Linux. */
#include <errno.h>
#include <unistd.h>
int __real_rename(const char *, const char *);
int __wrap_rename(const char *from, const char *to) {
    if (access(to, F_OK) == 0) {
        errno = EEXIST;
        return -1;
    }
    return __real_rename(from, to);
}
