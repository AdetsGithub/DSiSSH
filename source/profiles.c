#include "ssh_client.h"
#include "storage.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int field(const char *s, size_t n, int empty) {
    size_t l = strnlen(s, n);
    if (l >= n || (!empty && !l))
        return 0;
    for (size_t i = 0; i < l; i++)
        if ((unsigned char)s[i] < 32 || s[i] == 127)
            return 0;
    return 1;
}
int profile_valid(const SshProfile *p) {
    return p->port > 0 && p->port < 65536 && field(p->host, sizeof p->host, 0) &&
           field(p->user, sizeof p->user, 0) && field(p->key, sizeof p->key, 1);
}
int profiles_load(const char *path, SshProfile *p, int max) {
    if (storage_recover(path))
        return 0;
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    int n = 0;
    char line[512];
    while (n < max && fgets(line, sizeof line, f)) {
        if (!strchr(line, '\n')) {
            int c;
            while ((c = fgetc(f)) != '\n' && c != EOF) {
            }
            continue;
        }
        line[strcspn(line, "\r\n")] = 0;
        char *a = strchr(line, '\t');
        if (!a)
            continue;
        *a++ = 0;
        char *b = strchr(a, '\t');
        if (!b)
            continue;
        *b++ = 0;
        char *c = strchr(b, '\t');
        if (!c)
            continue;
        *c++ = 0;
        char *end;
        unsigned long port = strtoul(a, &end, 10);
        if (*end || port < 1 || port > 65535 || strlen(line) >= sizeof p[n].host ||
            strlen(b) >= sizeof p[n].user || strlen(c) >= sizeof p[n].key)
            continue;
        memset(&p[n], 0, sizeof p[n]);
        strcpy(p[n].host, line);
        strcpy(p[n].user, b);
        strcpy(p[n].key, c);
        p[n].port = (unsigned)port;
        if (profile_valid(&p[n]))
            n++;
    }
    fclose(f);
    return n;
}
int profiles_save(const char *path, const SshProfile *p, int n) {
    char tmp[256];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp)
        return -1;
    for (int i = 0; i < n; i++)
        if (!profile_valid(&p[i]))
            return -1;
    FILE *f = fopen(tmp, "w");
    if (!f)
        return -1;
    int fail = 0;
    for (int i = 0; i < n; i++)
        if (fprintf(f, "%s\t%u\t%s\t%s\n", p[i].host, p[i].port, p[i].user, p[i].key) < 0)
            fail = 1;
    if (fclose(f))
        fail = 1;
    if (fail) {
        remove(tmp);
        return -1;
    }
    return storage_replace(tmp, path);
}
