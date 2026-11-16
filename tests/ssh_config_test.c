#include "ssh_config.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int probes, reachable;
static int probe(void *ctx,const char *ip,unsigned port,unsigned ms) {
    (void)ctx;assert(!strcmp(ip,"192.168.1.15")&&port==22&&ms==1000);probes++;return reachable;
}
static void write_config(const char *text) {
    FILE *f=fopen("local/config-test","w");assert(f);fputs(text,f);fclose(f);
}
int main(void) {
    SshRoute *r=calloc(1,sizeof *r);assert(r);char error[256],aliases[8][SSH_HOST_MAX];
    write_config(
        "# ignored\nMatch host home exec \"nc -z -w 1 192.168.1.15 22\"\n"
        " HostName 192.168.1.15\n Port 22\nHost home\n HostName 203.0.113.1\n Port 2322\n User test\n"
        " IdentityFile ~/.ssh/home\n IdentitiesOnly yes\nHost gateway\n HostName gateway.example\n"
        " User gateway-user\n IdentityFile ~/.ssh/gateway\n IdentitiesOnly yes\n"
        "Host target alias\n HostName target.internal\n User remote\n ProxyJump gateway\n"
        "Host * !excluded\n Port 2200\n");
    assert(ssh_config_hosts("local/config-test",aliases,8)==4);
    reachable=1;
    assert(!ssh_config_route("local/config-test","local/keys","default","home",probe,NULL,r,error,sizeof error));
    assert(probes==1&&r->count==1&&!strcmp(r->endpoint[0].profile.host,"192.168.1.15"));
    assert(r->endpoint[0].profile.port==22&&r->endpoint[0].identity_count==1);
    assert(!strcmp(r->endpoint[0].identities[0],"local/keys/home"));
    reachable=0;
    assert(!ssh_config_route("local/config-test","local/keys","default","home",probe,NULL,r,error,sizeof error));
    assert(!strcmp(r->endpoint[0].profile.host,"203.0.113.1")&&r->endpoint[0].profile.port==2322);
    assert(!ssh_config_route("local/config-test","local/keys","default","target",probe,NULL,r,error,sizeof error));
    assert(r->count==2&&!strcmp(r->endpoint[0].profile.user,"gateway-user"));
    assert(!strcmp(r->endpoint[1].profile.host,"target.internal")&&r->endpoint[1].profile.port==2200);
    write_config("Host loop\n ProxyJump loop\n User test\n");
    assert(ssh_config_route("local/config-test","local/keys","default","loop",probe,NULL,r,error,sizeof error)<0);
    assert(strstr(error,"cycle"));
    write_config("Match host home exec \"touch /tmp/dsissh-should-never-execute\"\n HostName evil\n");
    assert(ssh_config_route("local/config-test","local/keys","default","home",probe,NULL,r,error,sizeof error)<0);
    assert(strstr(error,"Only nc"));
    write_config("Host foo\n ProxyCommand arbitrary-command\n");
    assert(ssh_config_route("local/config-test","local/keys","default","foo",probe,NULL,r,error,sizeof error)<0);
    assert(strstr(error,"Unsupported"));
    free(r);remove("local/config-test");
    puts("SSH config: first values, LAN/fallback, aliases, jumps, negation and explicit rejection passed");
}
