#ifndef ESPL_BENCH_H
#define ESPL_BENCH_H
#include "fabric.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
/* Conventional development boards only. No custom tile or PSRAM backend. */
enum { BT_CLIENT_ID=1, BT_BANK_ID=100, BT_ARENA=65536, BT_MAX_BLOCKS=64,
       BT_MAX_OPS=2*BT_MAX_BLOCKS+4, BT_MAX_SLOTS=9*BT_MAX_OPS+9,
       BT_GUARD=4, BT_DMA_SLOT=FR_SLOT+BT_GUARD };
typedef struct {char mode;uint32_t client_epoch,bank_epoch,hz,blocks,fault;} bt_config;
bool bt_parse_arm(const char *line,bt_config *out);
bool bt_config_valid(const bt_config *c);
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
    uint32_t index,operations,slots,bad_slots,hello_slots,retry_sends,digest;
    uint32_t unique_write,unique_read;
    uint32_t ticket,latency[BT_MAX_OPS];
    uint64_t start,op_start,last,hello_deadline,wire_us;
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
uint32_t bt_expected_ops(const bt_config *cfg);
uint8_t bt_pattern(uint32_t block,uint32_t byte);
uint32_t bt_quantile(const bt_actor *a,unsigned percent);
/* Terminal JSON is firmware-reported evidence, not physical admission.
 * Caller provides time, requested/realized clock and external link outcome. */
void bt_report(const bt_actor *a,const char *board,const char *source,
               uint32_t actual_hz,uint64_t elapsed_us,bool link_ok,const char *reason);
#endif
