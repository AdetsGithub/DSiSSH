#include "ssh_client.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    SshProfile p[2] =
        {{.host = "server.local", .user = "alice", .port = 2222},
         {.host = "192.168.0.3", .user = "bob", .key = "sd:/DSiSSH/id_rsa", .port = 22}},
               q[2];
    assert(profiles_save("local/profiles-test.tsv", p, 2) == 0);
    assert(profiles_load("local/profiles-test.tsv", q, 2) == 2);
    assert(!strcmp(q[1].key, p[1].key) && q[0].port == 2222);
    p[0].port = 2200;
    assert(profiles_save("local/profiles-test.tsv", p, 2) == 0);
    assert(profiles_load("local/profiles-test.tsv", q, 2) == 2 && q[0].port == 2200);
    remove("local/profiles-test.tsv.bak");
    assert(rename("local/profiles-test.tsv", "local/profiles-test.tsv.bak") == 0);
    assert(profiles_load("local/profiles-test.tsv", q, 2) == 2 && q[0].port == 2200);
    p[0].port = 65536;
    assert(!profile_valid(p));
    p[0].port = 22;
    strcpy(p[0].host, "bad\nhost");
    assert(profiles_save("local/profiles-test.tsv", p, 2) < 0);
    FILE *f = fopen("local/profiles-test.tsv", "w");
    assert(f);
    fputs("host\t-1\tuser\t\nhost\t22x\tuser\t\nhost\t22\tuser\t\n", f);
    fclose(f);
    assert(profiles_load("local/profiles-test.tsv", q, 2) == 1);
    puts("profiles: roundtrip and malformed input passed");
    return 0;
}
