#include "bench3.h"
#include <string.h>
#include <stdio.h>
#include <limits.h>
static bool number(const char **p,uint32_t *v){
    const char *s=*p;if(*s<'0'||*s>'9')return false;
    uint32_t x=0;
    do{unsigned d=(unsigned)(*s-'0');if(x>(UINT32_MAX-d)/10)return false;x=x*10+d;s++;}
    while(*s>='0'&&*s<='9');
    *p=s;*v=x;return true;
}
bool bt_token(const char *s){
    if(!s||strlen(s)!=16)return false;
    for(unsigned i=0;i<16;i++)if(!((s[i]>='0'&&s[i]<='9')||(s[i]>='a'&&s[i]<='f')))return false;
    return true;
}
uint64_t bt_expected_bytes(const bt_config *c){return (uint64_t)c->blocks*c->cycles*c->block_bytes;}
uint32_t bt_expected_ops(const bt_config *c){return c->cycles*(2*c->blocks+4);}
uint32_t bt_expected_slots(const bt_config *c){return 2+2*bt_expected_ops(c)+3*c->fault;}
bool bt_config_valid(const bt_config *c){
    if(!c||(c->mode!='A'&&c->mode!='B')||!c->client_epoch||!c->bank_epoch||
       c->client_epoch==c->bank_epoch||
       (c->hz!=1000000u&&c->hz!=2000000u&&c->hz!=5000000u&&c->hz!=10000000u)||
       (c->block_bytes!=64&&c->block_bytes!=256&&c->block_bytes!=512&&c->block_bytes!=960)||
       !c->blocks||c->blocks>BT_MAX_BLOCKS||!c->cycles||c->cycles>BT_MAX_CYCLES||
       c->fault>1||!c->max_seconds||c->max_seconds>BT_MAX_SECONDS)return false;
    if(bt_expected_bytes(c)>BT_MAX_BYTES)return false;
    /* Reject a deadline impossible even at requested raw clock. No promise actual rate fits. */
    return (uint64_t)bt_expected_slots(c)*FR_SLOT*8u < (uint64_t)c->max_seconds*c->hz;
}
bool bt_parse_arm(const char *s,bt_config *out){
    if(!s||!out||strncmp(s,"ARM3 ",5))return false;
    bt_config c={0};s+=5;c.mode=*s;if(c.mode!='A'&&c.mode!='B')return false;s++;
    uint32_t *fields[]={&c.client_epoch,&c.bank_epoch,&c.hz,&c.block_bytes,&c.blocks,&c.cycles,&c.fault,&c.max_seconds};
    for(unsigned i=0;i<8;i++){if(*s!=' ')return false;s++;if(!number(&s,fields[i]))return false;}
    if(*s||!bt_config_valid(&c))return false;
    *out=c;return true;
}
enum bt_console_kind bt_console(const char *line,char token[17],bt_config *out){
    if(!line||!token||!out)return BT_CONSOLE_REFUSED;
    if(!strncmp(line,"IDENT3 ",7)&&bt_token(line+7)){
        memcpy(token,line+7,17);return BT_CONSOLE_IDENT;
    }
    if(!bt_token(token)||strncmp(line,"ARM3 ",5)||strlen(line)<23||memcmp(line+5,token,16)||line[21]!=' ')return BT_CONSOLE_REFUSED;
    char canonical[128];int n=snprintf(canonical,sizeof canonical,"ARM3 %s",line+22);
    if(n<0||(size_t)n>=sizeof canonical||!bt_parse_arm(canonical,out))return BT_CONSOLE_REFUSED;
    return BT_CONSOLE_ARM;
}
bool bt_abort_command(const char *line,const char token[17]){
    return line&&bt_token(token)&&strlen(line)==23&&!strncmp(line,"ABORT3 ",7)&&!memcmp(line+7,token,16);
}
uint8_t bt_pattern(uint32_t cycle,uint32_t block,uint32_t byte,uint32_t block_bytes){
    /* Each block has explicit cycle and block tags; remaining bytes have
     * deterministic location pattern. No modulo-256 cycle alias. */
    if(byte<4)return (uint8_t)(cycle>>(byte*8));
    if(byte<8)return (uint8_t)(block>>((byte-4)*8));
    uint32_t k=block*block_bytes+byte;
    return (uint8_t)((k*37u+(k>>8)*13u+0x51u)^((k>>5)+block*7u));
}
uint32_t bt_hist_upper(unsigned bin){
    if(bin==0)return 1;
    if(bin>=62)return UINT32_MAX;
    /* 1,2,3,4,6,8,12,16,... approximately half-octave buckets. */
    unsigned e=(bin+1)/2;
    return (bin&1)?(1u<<e):(3u<<(e-1));
}
static void fail(bt_actor *a){a->failed=true;a->phase=BT_FAILED;}
static void handle(uint8_t *p,fr_handle h){fr_put32(p,h.id);fr_put32(p+4,h.generation);}
static void span(bt_actor *a,uint32_t block){
    handle(a->body,a->handle);fr_put32(a->body+8,block*a->cfg.block_bytes);
    fr_put32(a->body+12,a->cfg.block_bytes);
}
static void payload(bt_actor *a,uint32_t block,uint8_t *out){
    for(uint32_t i=0;i<a->cfg.block_bytes;i++)out[i]=bt_pattern(a->cycle,block,i,a->cfg.block_bytes);
}
bool bt_init(bt_actor *a,const bt_config *cfg,bool rp,uint8_t *arena,uint64_t now){
    if(!a||!bt_config_valid(cfg)||!arena||now>UINT64_MAX-3000000u)return false;
    memset(a,0,sizeof *a);a->cfg=*cfg;a->arena=arena;
    a->client_role=(cfg->mode=='A')==rp;a->phase=BT_HELLO;
    a->start=a->last=now;a->hello_deadline=now+3000000u;
    a->digest=2166136261u;
    if(a->client_role)return fr_client_init(&a->client,BT_CLIENT_ID,BT_BANK_ID,cfg->client_epoch,cfg->bank_epoch)&&fr_master_init(&a->master,&a->client);
    memset(arena,0xa5,BT_ARENA);
    return fr_bank_init(&a->bank,BT_BANK_ID,cfg->bank_epoch,arena,BT_ARENA)&&
        fr_bank_bind(&a->bank,BT_CLIENT_ID,cfg->client_epoch)&&fr_fd_init(&a->slave,&a->bank,BT_CLIENT_ID);
}
bool bt_finished(const bt_actor *a){return a&&(a->failed||(a->client_role&&a->phase==BT_DONE));}
bool bt_success(const bt_actor *a){
    if(!a||a->failed||a->prepared||a->queued||a->bad_slots||a->slots!=bt_expected_slots(&a->cfg))return false;
    uint64_t bytes=bt_expected_bytes(&a->cfg);
    if(a->client_role)return a->phase==BT_DONE&&a->cycle==a->cfg.cycles&&a->operations==bt_expected_ops(&a->cfg)&&
        a->unique_write==bytes&&a->unique_read==bytes&&a->dropped==(a->cfg.fault!=0)&&a->retry_sends==a->cfg.fault;
    return a->bank.stats.accepted==bt_expected_ops(&a->cfg)&&a->bank.stats.live_objects==0&&
        a->bank.stats.used_pages==0&&a->bank.stats.write_bytes==bytes&&
        a->bank.stats.read_bytes==bytes+(uint64_t)a->cfg.cycles*a->cfg.block_bytes&&
        a->bank.stats.rejected==0&&a->bank.stats.replayed==(uint64_t)a->cfg.fault;
}
static bool begin_op(bt_actor *a,uint64_t now){
    uint8_t op=0;size_t n=0;
    switch(a->phase){
    case BT_ALLOC:op=FR_ALLOC;fr_put32(a->body,a->cfg.blocks*a->cfg.block_bytes);fr_put32(a->body+4,256);n=8;break;
    case BT_WRITE:op=FR_WRITE;span(a,a->index);payload(a,a->index,a->body+16);n=16+a->cfg.block_bytes;break;
    case BT_READ:op=FR_READ;span(a,a->index);n=16;break;
    case BT_CRC:op=FR_CRC;span(a,0);n=16;break;
    case BT_FREE:op=FR_FREE;handle(a->body,a->handle);n=8;break;
    case BT_STATUS:op=FR_STATUS;n=0;break;
    default:return false;
    }
    if(now>UINT64_MAX-3000000u)return false;
    a->op_start=now;
    return fr_client_begin(&a->client,op,a->body,n,a->client.next)&&
        fr_master_start(&a->master,now,now+3000000u);
}
bool bt_prepare(bt_actor *a,uint64_t now,const uint8_t **tx,uint8_t **rx){
    if(!a||!tx||!rx||a->prepared||a->queued||bt_finished(a)||now<a->last||
       a->slots>=bt_expected_slots(&a->cfg))return false;
    a->last=now;
    if(!a->slots){a->start=now;if(now>UINT64_MAX-3000000u){fail(a);return false;}a->hello_deadline=now+3000000u;}
    if(!a->client_role){
        if(!fr_fd_prepare(&a->slave,&a->ticket,&a->tx,&a->rx)){fail(a);return false;}
    }else if(a->phase==BT_HELLO){
        if(now>=a->hello_deadline||a->hello_slots>=9){fail(a);return false;}
        if(a->hello_slots%3==0){
            if(!fr_client_hello(&a->client,(uint8_t*)a->raw_tx)){fail(a);return false;}
        }else{
            fr_frame poll={.type=FR_IDLE,.src=BT_CLIENT_ID,.dst=BT_BANK_ID,.epoch=a->cfg.client_epoch};
            if(!fr_encode((uint8_t*)a->raw_tx,&poll)){fail(a);return false;}
        }
        a->tx=(const uint8_t*)a->raw_tx;a->rx=(uint8_t*)a->raw_rx;
        memset(a->rx,0,FR_SLOT);
    }else{
        if(!a->client.pending&&!begin_op(a,now)){fail(a);return false;}
        if(!fr_master_prepare(&a->master,now,&a->ticket,&a->tx,&a->rx)){fail(a);return false;}
    }
    a->prepared=true;*tx=a->tx;*rx=a->rx;return true;
}
bool bt_queued(bt_actor *a){
    if(!a||!a->prepared||a->queued||a->failed)return false;
    bool ok=true;
    if(!a->client_role)ok=fr_fd_queued(&a->slave,a->ticket);
    else if(a->phase!=BT_HELLO)ok=fr_master_queued(&a->master,a->ticket);
    if(!ok){fail(a);return false;}
    a->queued=true;return true;
}
static bool advance(bt_actor *a,const fr_frame *f,uint64_t now){
    if(fr_get16(f->payload)!=FR_OK||a->operations>=bt_expected_ops(&a->cfg)||now<a->op_start||now-a->op_start>UINT32_MAX)return false;
    uint32_t latency=(uint32_t)(now-a->op_start);unsigned bin=0;
    while(bin<BT_HIST-1&&latency>bt_hist_upper(bin))bin++;
    a->hist[bin]++;a->operations++;a->lat_sum+=latency;if(latency>a->lat_max)a->lat_max=latency;
    a->retry_sends+=(uint32_t)(a->master.sends-1u);
    switch(a->phase){
    case BT_ALLOC:
        a->handle=(fr_handle){fr_get32(f->payload+4),fr_get32(f->payload+8)};
        a->phase=BT_WRITE;a->index=0;break;
    case BT_WRITE:
        a->unique_write+=a->cfg.block_bytes;if(++a->index==a->cfg.blocks){a->phase=BT_READ;a->index=0;}break;
    case BT_READ:
        if(f->len!=4+a->cfg.block_bytes)return false;
        for(uint32_t i=0;i<a->cfg.block_bytes;i++)if(f->payload[4+i]!=bt_pattern(a->cycle,a->index,i,a->cfg.block_bytes))return false;
        /* Streaming digest of actual block CRCs; independent Python oracle. */
        a->digest=(a->digest^fr_crc32(f->payload+4,a->cfg.block_bytes))*16777619u;
        a->unique_read+=a->cfg.block_bytes;
        if(++a->index==a->cfg.blocks){a->phase=BT_CRC;a->index=0;}break;
    case BT_CRC:
        payload(a,0,a->body);
        if(fr_get32(f->payload+4)!=fr_crc32(a->body,a->cfg.block_bytes))return false;
        a->phase=BT_FREE;break;
    case BT_FREE:a->phase=BT_STATUS;break;
    case BT_STATUS:
        if(fr_get32(f->payload+4)||fr_get32(f->payload+8)||fr_get32(f->payload+12)!=BT_ARENA)return false;
        a->cycle++;
        a->phase=a->cycle==a->cfg.cycles?BT_DONE:BT_ALLOC;break;
    default:return false;
    }
    return true;
}
bool bt_complete(bt_actor *a,size_t n,uint64_t now){
    if(!a||!a->prepared||!a->queued||now<a->last||a->failed)return false;
    a->prepared=a->queued=false;a->last=now;a->slots++;
    if(n!=FR_SLOT){a->bad_slots++;fail(a);return false;}
    if(!a->client_role){
        if(!fr_fd_complete(&a->slave,a->ticket,n)){fail(a);return false;}
        return true;
    }
    fr_frame r;
    if(a->phase==BT_HELLO){
        a->hello_slots++;
        if(fr_client_caps(&a->client,a->rx,n,&r)){
            if(fr_get32(r.payload+12)!=BT_ARENA){fail(a);return false;}
            a->phase=BT_ALLOC;
        }else if(a->hello_slots>=9||now>=a->hello_deadline){fail(a);return false;}
        return true;
    }
    if(a->cfg.fault&&!a->dropped&&a->phase==BT_ALLOC&&fr_decode(a->rx,n,&r)&&
       r.type==FR_REPLY&&r.src==BT_BANK_ID&&r.dst==BT_CLIENT_ID&&r.epoch==a->cfg.bank_epoch&&
       r.seq==a->client.next&&r.ack==r.seq&&r.job==a->client.next&&r.len==16&&fr_get16(r.payload)==FR_OK){
        a->dropped=true;memset(a->rx,0,FR_SLOT);
    }
    if(!fr_master_complete(&a->master,a->ticket,n,now)){fail(a);return false;}
    if(a->master.result==FR_MASTER_UNKNOWN){fail(a);return false;}
    if(a->master.result==FR_MASTER_DONE&&(!fr_master_reply(&a->master,&r)||!advance(a,&r,now))){fail(a);return false;}
    return true;
}
uint32_t bt_quantile(const bt_actor *a,unsigned p){
    if(!a||!a->operations||!p||p>100)return 0;
    uint64_t rank=((uint64_t)a->operations*p+99)/100,n=0;
    for(unsigned i=0;i<BT_HIST;i++){n+=a->hist[i];if(n>=rank){uint32_t u=bt_hist_upper(i);return u<a->lat_max?u:a->lat_max;}}
    return 0;
}
void bt_identity(const char *board,const char *source,const char *token){
    printf("FABRIC3_ID {\"schema\":3,\"board\":\"%s\",\"source\":\"%s\",\"token\":\"%s\",\"state\":\"WAIT_ARM\",\"arena\":%u}\n",board,source,token,BT_ARENA);
    fflush(stdout);
}
void bt_armed(const char *board,const char *token,const bt_config *c){
    printf("FABRIC3_ARMED {\"board\":\"%s\",\"token\":\"%s\",\"mode\":\"%c\",\"client_epoch\":%lu,\"bank_epoch\":%lu,\"hz\":%lu,\"block_bytes\":%lu,\"blocks\":%lu,\"cycles\":%lu,\"fault\":%lu,\"max_seconds\":%lu}\n",
        board,token,c->mode,(unsigned long)c->client_epoch,(unsigned long)c->bank_epoch,(unsigned long)c->hz,(unsigned long)c->block_bytes,(unsigned long)c->blocks,(unsigned long)c->cycles,(unsigned long)c->fault,(unsigned long)c->max_seconds);fflush(stdout);
}
void bt_report(const bt_actor *a,const char *board,const char *source,const char *token,uint32_t hz,uint64_t elapsed,bool link_ok,const char *reason){
    bool ok=link_ok&&bt_success(a);
    printf("FABRIC3_RESULT {\"schema\":3,\"evidence_kind\":\"firmware_report_unverified\",\"physical_admission\":false,"
        "\"board\":\"%s\",\"source\":\"%s\",\"token\":\"%s\",\"mode\":\"%c\",\"role\":\"%s\","
        "\"client_epoch\":%lu,\"bank_epoch\":%lu,\"requested_hz\":%lu,\"actual_hz\":%lu,"
        "\"block_bytes\":%lu,\"blocks\":%lu,\"cycles\":%lu,\"fault\":%lu,\"max_seconds\":%lu,"
        "\"result\":\"%s\",\"reason\":\"%s\",\"elapsed_us\":%llu,\"wire_us\":%llu,\"service_us\":%llu,\"wait_us\":%llu,"
        "\"slots\":%lu,\"bad_slots\":%lu,\"operations\":%llu,\"replays\":%llu,\"retry_sends\":%lu,\"injected_drop\":%u,"
        "\"write_bytes\":%llu,\"read_bytes\":%llu,\"live_objects\":%lu,\"used_pages\":%lu,\"rejected\":%llu,"
        "\"digest\":\"%08lx\",\"p50_upper_us\":%lu,\"p95_upper_us\":%lu,\"p99_upper_us\":%lu,\"max_us\":%lu,\"lat_sum_us\":%llu,\"lat_hist\":[",
        board,source,token,a->cfg.mode,a->client_role?"client":"bank",(unsigned long)a->cfg.client_epoch,(unsigned long)a->cfg.bank_epoch,
        (unsigned long)a->cfg.hz,(unsigned long)hz,(unsigned long)a->cfg.block_bytes,(unsigned long)a->cfg.blocks,(unsigned long)a->cfg.cycles,(unsigned long)a->cfg.fault,(unsigned long)a->cfg.max_seconds,
        ok?"PASS_CANDIDATE":"FAIL",reason,(unsigned long long)elapsed,(unsigned long long)a->wire_us,(unsigned long long)a->service_us,(unsigned long long)a->wait_us,
        (unsigned long)a->slots,(unsigned long)a->bad_slots,(unsigned long long)(a->client_role?a->operations:a->bank.stats.accepted),(unsigned long long)a->bank.stats.replayed,
        (unsigned long)a->retry_sends,(unsigned)a->dropped,(unsigned long long)(a->client_role?a->unique_write:a->bank.stats.write_bytes),
        (unsigned long long)(a->client_role?a->unique_read:a->bank.stats.read_bytes),(unsigned long)a->bank.stats.live_objects,(unsigned long)a->bank.stats.used_pages,(unsigned long long)a->bank.stats.rejected,
        (unsigned long)a->digest,(unsigned long)bt_quantile(a,50),(unsigned long)bt_quantile(a,95),(unsigned long)bt_quantile(a,99),(unsigned long)a->lat_max,(unsigned long long)a->lat_sum);
    for(unsigned i=0;i<BT_HIST;i++)printf("%s%lu",i?",":"",(unsigned long)a->hist[i]);
    printf("],\"cpu_window_us\":%llu,\"cpu_idle_us\":%llu,\"cpu_util_permille\":",(unsigned long long)a->cpu_window_us,(unsigned long long)a->cpu_idle_us);
    if(a->cpu_valid&&a->cpu_window_us&&a->cpu_idle_us<=a->cpu_window_us)
        printf("%lu",(unsigned long)((a->cpu_window_us-a->cpu_idle_us)*1000u/a->cpu_window_us));
    else printf("null");
    puts("}");fflush(stdout);
}
