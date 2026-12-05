/* MIT, DSiWiFi. Shared version-1 network file contract; no SDK dependencies.
 * Keep identical in DSiWiFi and DSiSSH (scripts/check.sh verifies this).
 * Header: DSiWiFi 1\n. Each record: name-hex<TAB>ssid-hex<TAB>open|wpa2<TAB>key-hex\n.
 * A selection contains exactly one record. No credentials may be logged. */
#ifndef DSIWIFI_SELECTED_NETWORK_H
#define DSIWIFI_SELECTED_NETWORK_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    char name[33];
    unsigned char ssid[32];
    unsigned ssid_len;
    int secure;
    char key[65];
} WifiProfile;

static inline int wn_nibble(int c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}
static inline int wn_valid(const WifiProfile *p) {
    size_t n = strnlen(p->name, sizeof p->name), k = strnlen(p->key, sizeof p->key);
    if (!n || n > 32 || !p->ssid_len || p->ssid_len > 32 || (p->secure != 0 && p->secure != 1) ||
        k > 64)
        return 0;
    for (size_t i = 0; i < n; i++)
        if ((unsigned char)p->name[i] < 32 || (unsigned char)p->name[i] > 126)
            return 0;
    if (!p->secure)
        return k == 0;
    if (k == 64) {
        for (size_t i = 0; i < k; i++)
            if (wn_nibble(p->key[i]) < 0)
                return 0;
        return 1;
    }
    if (k < 8 || k > 63)
        return 0;
    for (size_t i = 0; i < k; i++)
        if ((unsigned char)p->key[i] < 32 || (unsigned char)p->key[i] > 126)
            return 0;
    return 1;
}
static inline int wn_unhex(const char *s, unsigned char *out, size_t max) {
    size_t n = strlen(s);
    if ((n & 1) || n / 2 > max)
        return -1;
    for (size_t i = 0; i < n; i += 2) {
        int a = wn_nibble(s[i]), b = wn_nibble(s[i + 1]);
        if (a < 0 || b < 0)
            return -1;
        out[i / 2] = (unsigned char)(a * 16 + b);
    }
    return (int)(n / 2);
}
static inline int wn_parse(char *line, WifiProfile *out) {
    char *fields[4];
    fields[0] = line;
    for (int i = 1; i < 4; i++) {
        char *tab = strchr(fields[i - 1], '\t');
        if (!tab)
            return -1;
        *tab = 0;
        fields[i] = tab + 1;
    }
    if (strchr(fields[3], '\t'))
        return -1;
    WifiProfile p = {0};
    int name = wn_unhex(fields[0], (unsigned char *)p.name, 32);
    int ssid = wn_unhex(fields[1], p.ssid, 32);
    int key = wn_unhex(fields[3], (unsigned char *)p.key, 64);
    if (name < 1 || ssid < 1 || key < 0 || memchr(p.name, 0, name) || memchr(p.key, 0, key))
        return -1;
    p.ssid_len = (unsigned)ssid;
    if (!strcmp(fields[2], "open"))
        p.secure = 0;
    else if (!strcmp(fields[2], "wpa2"))
        p.secure = 1;
    else
        return -1;
    if (!wn_valid(&p))
        return -1;
    *out = p;
    return 0;
}
/* Reject truncated/oversized records, binary input, extra records in selections.
 * Return 1 for a line, 0 for EOF, -1 for malformed input. */
static inline int wn_line(FILE *f, char *line, size_t size) {
    size_t n = 0;
    int c;
    while ((c = fgetc(f)) != EOF) {
        if (!c || n + 1 >= size)
            return -1;
        if (c == '\n') {
            line[n] = 0;
            return 1;
        }
        line[n++] = (char)c;
    }
    return ferror(f) || n ? -1 : 0;
}
static inline int wn_read_selection(const char *path, WifiProfile *out) {
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    char line[320];
    WifiProfile p = {0};
    int ok = wn_line(f, line, sizeof line) == 1 && !strcmp(line, "DSiWiFi 1") &&
             wn_line(f, line, sizeof line) == 1 && !wn_parse(line, &p) &&
             wn_line(f, line, sizeof line) == 0;
    fclose(f);
    if (ok)
        *out = p;
    memset(&p, 0, sizeof p);
    memset(line, 0, sizeof line);
    return ok ? 0 : -1;
}
static inline void wn_wipe(void *p, size_t n) {
    volatile unsigned char *b = (volatile unsigned char *)p;
    while (n--)
        *b++ = 0;
}
#endif
