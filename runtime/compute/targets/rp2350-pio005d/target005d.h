#ifndef ESPL_TARGET005D_H
#define ESPL_TARGET005D_H
#include "block005c.h"
#include "psram_guard.h"
/* Exclusive serialized owner. Bind itself does not touch physical pins. */
typedef struct {
 bool cold_session,attempted,terminal,loaded[3];
 int sm,dma; unsigned offset[3]; uint32_t sys_hz,requested_hz;
 b005c_storage storage;
} b005d_target;
bool b005d_target_bind(b005d_target *,bool,cm_psram_io *);
void b005d_safe_idle(b005d_target *);
#endif
