/* Lifecycle: stop the app and the local model when the browser is gone */
#ifndef QP_LIFE_H
#define QP_LIFE_H
#include "platform.h"
#define LIFE_GRACE_S 240
#define LIFE_BYE_S 12
extern _Atomic time_t life_last_ping, life_bye_at;
void life_start(void);
#endif
