#ifndef ESPL_BENCH3_H
#define ESPL_BENCH3_H
#include "fabric.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
/* Internal SRAM only. All traffic uses the already-versioned ESPL v0 service. */
enum { BT_CLIENT_ID=1, BT_BANK_ID=100, BT_ARENA=65536, BT_MAX_BLOCKS=64,
       BT_MAX_CYCLES=65536, BT_MAX_SECONDS=21600, BT_HIST=64,
       BT_GUARD=4, BT_DMA_SLOT=FR_SLOT+BT_GUARD };
#define BT_MAX_BYTES (UINT64_C(1024)*1024*1024)
typedef struct {
    char mode;
    uint32_t client_epoch,bank_epoch,hz,block_bytes,blocks,cycles,fault,max_seconds;
} bt_config;
bool bt_parse_arm(const char *line,bt_config *out);
bool bt_config_valid(const bt_config *c);
bool bt_token(const char *s);
enum bt_console_kind {BT_CONSOLE_REFUSED,BT_CONSOLE_IDENT,BT_CONSOLE_ARM};
enum bt_console_kind bt_console(const char *line,char token[17],bt_config *out);
bool bt_abort_command(const char *line,const char token[17]);
uint64_t bt_expected_bytes(const bt_config *c);
uint32_t bt_expected_ops(const bt_config *c);
uint32_t bt_expected_slots(const bt_config *c);
uint32_t bt_hist_upper(unsigned bin);
enum bt_phase {BT_HELLO,BT_ALLOC,BT_WRITE,BT_READ,BT_CRC,BT_FREE,BT_STATUS,BT_DONE,BT_FAILED};
typedef struct {
    bt_config cfg;
    bool client_role,prepared,queued,dropped,failed;
    fr_bank bank;
    fr_fd slave;
    fr_client client;
    fr_master master;
    fr_handle handle;
    enum bt_phase phase;
    uint32_t cycle,index,operations,slots,bad_slots,hello_slots,retry_sends,digest;
    uint64_t unique_write,unique_read;
    uint32_t ticket,hist[BT_HIST],lat_max;
    uint64_t lat_sum,start,op_start,last,hello_deadline,wire_us,service_us,wait_us;
    uint64_t cpu_window_us,cpu_idle_us;
    bool cpu_valid;
    uint32_t raw_tx[FR_SLOT/4],raw_rx[FR_SLOT/4];
    uint8_t body[FR_PAYLOAD],*arena;
    uint8_t *rx;
    const uint8_t *tx;
} bt_actor;
bool bt_init(bt_actor *a,const bt_config *cfg,bool rp,uint8_t *arena,uint64_t now);
bool bt_prepare(bt_actor *a,uint64_t now,const uint8_t **tx,uint8_t **rx);
bool bt_queued(bt_actor *a);
bool bt_complete(bt_actor *a,size_t n,uint64_t now);
bool bt_finished(const bt_actor *a);
bool bt_success(const bt_actor *a);
uint8_t bt_pattern(uint32_t cycle,uint32_t block,uint32_t byte,uint32_t block_bytes);
uint32_t bt_quantile(const bt_actor *a,unsigned percent);
void bt_identity(const char *board,const char *source,const char *token);
void bt_armed(const char *board,const char *token,const bt_config *c);
void bt_report(const bt_actor *a,const char *board,const char *source,const char *token,
               uint32_t actual_hz,uint64_t elapsed_us,bool link_ok,const char *reason);
#endif
