/* Per-request JSON response buffer */
#ifndef QP_RESPONSE_H
#define QP_RESPONSE_H
#include "platform.h"
extern TLS char response[1024 * 1024];
extern TLS size_t rp;
void resp_add(const char *s);
void resp_addrow(sqlite3_stmt *q);
void resp_error(const char *message);
void resp_ok(void);
/* Short names used by the API code. They avoid a clash with the C library's error(). */
#define add(s) resp_add(s)
#define addrow(q) resp_addrow(q)
#define error(m) resp_error(m)
#define ok() resp_ok()
#endif
