#ifndef MEMTILE_PG_RAIL_H
#define MEMTILE_PG_RAIL_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
/* ADC raw counts are diagnostic thresholds assuming nominal 3.3V reference.
 * They are NOT an electrical power-good comparator or proof of pin safety. */
enum { PG_OFF_MAX=124, PG_LO=2172, PG_HI=2296,
       PG_RAMP_US=5000, PG_DWELL_US=1000, PG_PULSE_US=10000,
       PG_DISCHARGE_US=20000, PG_GAP_US=500 };
typedef enum {PG_IDLE,PG_RAMP,PG_DWELL,PG_ON,PG_DISCHARGE,PG_LOCKED} pg_state;
typedef enum {PG_NONE,PG_SCOPE_ONLY,PG_OFF_NOT_LOW,PG_OVERVOLT,PG_RAMP_TIMEOUT,
    PG_DROOP,PG_SAMPLE_GAP,PG_ABORT,PG_DISCHARGE_FAIL,PG_PREP_FAIL} pg_result;
typedef struct {
    pg_state state;
    pg_result result;
    uint32_t start,last,stable,off;
    uint16_t minimum,maximum,last_adc;
    bool saw_stable, discharge_failed;
} pg_machine;
typedef enum {PG_INVALID,PG_STATUS,PG_PULSE,PG_STOP} pg_command;
void pg_init(pg_machine *p);
bool pg_begin(pg_machine *p,uint32_t now,uint16_t adc);
void pg_step(pg_machine *p,uint32_t now,uint16_t adc);
void pg_stop(pg_machine *p,uint32_t now,pg_result why);
bool pg_enable(const pg_machine *p);
pg_command pg_parse(const char *s,size_t n);
#endif
