#ifndef ESPL_BLOCK005C_H
#define ESPL_BLOCK005C_H
#include <stdbool.h>
#include <stdint.h>
#define B005C_CAPACITY UINT32_C(8388608)
#define B005C_PAGE UINT32_C(1024)
typedef struct {
    void *ctx;
    bool (*identify)(void *,uint8_t [8]);
    bool (*read16)(void *,uint32_t,uint8_t [16]);
    bool (*write12)(void *,uint32_t,const uint8_t [12]);
    void (*stop)(void *);
} b005c_bus;
typedef struct { b005c_bus bus; bool identified,terminal; } b005c_storage;
bool b005c_init(b005c_storage *,const b005c_bus *);
bool b005c_identify(b005c_storage *,uint8_t [8]);
bool b005c_read(b005c_storage *,uint32_t,uint8_t *,uint32_t);
bool b005c_write(b005c_storage *,uint32_t,const uint8_t *,uint32_t);
void b005c_stop(b005c_storage *);
#endif
