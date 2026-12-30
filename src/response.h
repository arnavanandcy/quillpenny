/* Per-request JSON response buffer */
#ifndef QP_RESPONSE_H
#define QP_RESPONSE_H
#include "platform.h"
#include "sbuf.h"
extern TLS char response[1024 * 1024];
extern TLS size_t rp;
void resp_add(const char *s);
void resp_error(const char *message);
void resp_ok(void);
/* A body of any size and type instead of the fixed JSON buffer. Takes ownership of the buffer's memory. */
void resp_take(SBuf *b, const char *type);
extern TLS SBuf resp_blob;
extern TLS const char *resp_type;
/* Short names used by the API code. They avoid a clash with the C library's error(). */
#define add(s) resp_add(s)
#define error(m) resp_error(m)
#define ok() resp_ok()
#endif
