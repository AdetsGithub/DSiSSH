#include "ssh_config.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
static int bad(char *error, size_t size, const char *why, int line) {
    snprintf(error, size, "SSH config line %d: %s", line, why);
    return -1;
}
static int copy(char *out, size_t size, const char *s) {
    if (strlen(s) >= size)
        return -1;
    strcpy(out, s);
    return 0;
}
/* Quotes, comments and keyword=value are accepted. No interpolation/execution. */
static int tokens(char *s, char **a, int max) {
    int n = 0;
    char *r = s, *w = s;
    while (*r) {
        while (isspace((unsigned char)*r) || *r == '=')
            r++;
        if (!*r || *r == '#')
            break;
        if (n == max)
            return -1;
        a[n++] = w;
        char quote = 0;
        while (*r) {
            char c = *r++;
            if (quote) {
                if (c == quote)
                    quote = 0;
                else
                    *w++ = c;
            } else if (c == '"' || c == '\'')
                quote = c;
            else if (c == '#') {
                r--;
                break;
            } else if (isspace((unsigned char)c) || (c == '=' && n == 1))
                break;
            else
                *w++ = c;
        }
        if (quote)
            return -1;
        *w++ = 0;
    }
    return n;
}
static int pattern(const char *p, const char *s) {
    if (!*p)
        return !*s;
    if (*p == '*')
        return pattern(p + 1, s) || (*s && pattern(p, s + 1));
    return *s && (*p == '?' || tolower((unsigned char)*p) == tolower((unsigned char)*s)) &&
           pattern(p + 1, s + 1);
}
static int matches(char **a, int n, const char *host) {
    int yes = 0;
    for (int i = 0; i < n; i++) {
        char *p = a[i];
        int negate = *p == '!';
        if (negate)
            p++;
        if (pattern(p, host)) {
            if (negate)
                return 0;
            yes = 1;
        }
    }
    return yes;
}
static int number(const char *s, unsigned max, unsigned *out) {
    if (!*s)
        return -1;
    char *end;
    unsigned long n = strtoul(s, &end, 10);
    if (*end || !n || n > max)
        return -1;
    *out = (unsigned)n;
    return 0;
}
static int identity(SshEndpoint *e, const char *dir, const char *value) {
    char path[SSH_KEY_MAX];
    if (!strcmp(value, "none"))
        return 0;
    if (!strncmp(value, "~/.ssh/", 7)) {
        if (strstr(value + 7, "..") || strchr(value + 7, '/'))
            return -1;
        if (snprintf(path, sizeof path, "%s/%s", dir, value + 7) >= (int)sizeof path)
            return -1;
    } else if (copy(path, sizeof path, value))
        return -1;
    for (int i = 0; i < e->identity_count; i++)
        if (!strcmp(e->identities[i], path))
            return 0;
    if (e->identity_count == SSH_IDENTITIES)
        return -1;
    strcpy(e->identities[e->identity_count++], path);
    return 0;
}
int ssh_config_hosts(const char *path, char aliases[][SSH_HOST_MAX], int max) {
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    char line[1024], *a[32];
    int count = 0;
    while (fgets(line, sizeof line, f)) {
        int n = tokens(line, a, 32);
        if (n < 2 || strcasecmp(a[0], "Host"))
            continue;
        for (int i = 1; i < n && count < max; i++) {
            if (strpbrk(a[i], "*?!") || strlen(a[i]) >= SSH_HOST_MAX)
                continue;
            int seen = 0;
            for (int j = 0; j < count; j++)
                seen |= !strcasecmp(aliases[j], a[i]);
            if (!seen)
                strcpy(aliases[count++], a[i]);
        }
    }
    fclose(f);
    return count;
}
static int endpoint(const char *path, const char *dir, const char *user, const char *alias,
                    SshProbe probe, void *ctx, SshEndpoint *e, char *err, size_t size) {
    FILE *f = fopen(path, "r");
    if (!f)
        return bad(err, size, "Cannot open config", 0);
    memset(e, 0, sizeof *e);
    if (copy(e->alias, sizeof e->alias, alias)) {
        fclose(f);
        return bad(err, size, "Alias too long", 0);
    }
    char line[1024], *a[32];
    int lineno = 0, active = 1, flags = 0, result = -1;
    while (fgets(line, sizeof line, f)) {
        lineno++;
        if (!strchr(line, '\n') && !feof(f)) {
            bad(err, size, "Line too long", lineno);
            goto out;
        }
        int n = tokens(line, a, 32);
        if (n < 0) {
            bad(err, size, "Invalid quoting", lineno);
            goto out;
        }
        if (!n)
            continue;
        if (!strcasecmp(a[0], "Host")) {
            active = matches(a + 1, n - 1, alias);
            continue;
        }
        if (!strcasecmp(a[0], "Match")) {
            if (n == 2 && !strcasecmp(a[1], "all")) {
                active = 1;
                continue;
            }
            if (n != 5 || strcasecmp(a[1], "host") || strcasecmp(a[3], "exec")) {
                bad(err, size, "Unsupported Match rule", lineno);
                goto out;
            }
            char *pats[1] = {a[2]};
            active = matches(pats, 1, e->profile.host[0] ? e->profile.host : alias);
            if (active) {
                char *cmd[8];
                int nc = tokens(a[4], cmd, 8);
                unsigned seconds, port;
                if (nc != 6 || strcmp(cmd[0], "nc") || strcmp(cmd[1], "-z") ||
                    strcmp(cmd[2], "-w") || number(cmd[3], 5, &seconds) ||
                    number(cmd[5], 65535, &port) ||
                    strspn(cmd[4], "0123456789.") != strlen(cmd[4])) {
                    bad(err, size, "Only nc -z -w seconds IPv4 port is supported", lineno);
                    goto out;
                }
                active = probe && probe(ctx, cmd[4], port, seconds * 1000) > 0;
            }
            continue;
        }
        if (!active)
            continue;
        if (n != 2) {
            bad(err, size, "Expected one value", lineno);
            goto out;
        }
        if (!strcasecmp(a[0], "HostName")) {
            if (!(flags & 1) && copy(e->profile.host, sizeof e->profile.host, a[1]))
                goto long_value;
            flags |= 1;
        } else if (!strcasecmp(a[0], "User")) {
            if (!(flags & 2) && copy(e->profile.user, sizeof e->profile.user, a[1]))
                goto long_value;
            flags |= 2;
        } else if (!strcasecmp(a[0], "Port")) {
            unsigned port;
            if (number(a[1], 65535, &port)) {
                bad(err, size, "Invalid port", lineno);
                goto out;
            }
            if (!(flags & 4))
                e->profile.port = port;
            flags |= 4;
        } else if (!strcasecmp(a[0], "IdentityFile")) {
            if (identity(e, dir, a[1]))
                goto long_value;
        } else if (!strcasecmp(a[0], "IdentitiesOnly")) {
            if (strcasecmp(a[1], "yes") && strcasecmp(a[1], "no")) {
                bad(err, size, "Invalid IdentitiesOnly", lineno);
                goto out;
            }
            if (!(flags & 8))
                e->identities_only = !strcasecmp(a[1], "yes");
            flags |= 8;
        } else if (!strcasecmp(a[0], "ProxyJump")) {
            if (!(flags & 16) && strcmp(a[1], "none") && copy(e->jump, sizeof e->jump, a[1]))
                goto long_value;
            flags |= 16;
        } else {
            bad(err, size, "Unsupported active directive", lineno);
            goto out;
        }
        continue;
    long_value:
        bad(err, size, "Value or identity list too long", lineno);
        goto out;
    }
    if (ferror(f)) {
        bad(err, size, "Read failure", lineno);
        goto out;
    }
    if (!(flags & 1) && copy(e->profile.host, sizeof e->profile.host, alias))
        goto out;
    if (!(flags & 2) && copy(e->profile.user, sizeof e->profile.user, user))
        goto out;
    if (!(flags & 4))
        e->profile.port = 22;
    e->explicit_identities = e->identity_count;
    if (!e->identities_only) {
        char list[SSH_KEY_MAX];
        if (snprintf(list, sizeof list, "%s/identities.list", dir) >= (int)sizeof list)
            goto out;
        FILE *ids = fopen(list, "r");
        if (ids) {
            while (fgets(line, sizeof line, ids)) {
                line[strcspn(line, "\r\n")] = 0;
                if (!*line || *line == '#')
                    continue;
                if (identity(e, dir, line)) {
                    fclose(ids);
                    goto long_value;
                }
            }
            fclose(ids);
        }
    }
    if (!profile_valid(&e->profile)) {
        bad(err, size, "Missing/invalid connection fields", lineno);
        goto out;
    }
    result = 0;
out:
    fclose(f);
    return result;
}
static int route_add(const char *path, const char *dir, const char *user, const char *alias,
                     SshProbe probe, void *ctx, SshRoute *r, const char **stack, int depth,
                     char *err, size_t size) {
    if (depth >= SSH_ROUTE_HOPS)
        return bad(err, size, "ProxyJump too deep", 0);
    for (int i = 0; i < depth; i++)
        if (!strcasecmp(stack[i], alias))
            return bad(err, size, "ProxyJump cycle", 0);
    stack[depth] = alias;
    SshEndpoint *e = calloc(1, sizeof *e);
    if (!e)
        return bad(err, size, "Out of memory", 0);
    int rc = endpoint(path, dir, user, alias, probe, ctx, e, err, size);
    if (!rc && e->jump[0]) {
        if (strpbrk(e->jump, ",@:"))
            rc = bad(err, size, "Use a Host alias for each ProxyJump", 0);
        else
            rc = route_add(path, dir, user, e->jump, probe, ctx, r, stack, depth + 1, err, size);
    }
    if (!rc) {
        if (r->count == SSH_ROUTE_HOPS)
            rc = bad(err, size, "Too many jump hosts", 0);
        else
            r->endpoint[r->count++] = *e;
    }
    free(e);
    return rc;
}
int ssh_config_route(const char *path, const char *dir, const char *user, const char *alias,
                     SshProbe probe, void *ctx, SshRoute *r, char *err, size_t size) {
    memset(r, 0, sizeof *r);
    if (size)
        err[0] = 0;
    const char *stack[SSH_ROUTE_HOPS];
    return route_add(path, dir, user, alias, probe, ctx, r, stack, 0, err, size);
}
