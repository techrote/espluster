#ifndef ESPL_TARGET005C_H
#define ESPL_TARGET005C_H
#include "block005c.h"
#include "psram_guard.h"
typedef struct { bool cold_session,attempted,terminal; uint32_t sys_hz,requested_hz; b005c_storage storage; } b005c_target;
/* Pure software binding only; no pins driven until a separate, externally
 * admitted caller invokes probe. No caller exists in the safe diagnostic. */
bool b005c_target_bind(b005c_target *,bool,cm_psram_io *);
#endif
