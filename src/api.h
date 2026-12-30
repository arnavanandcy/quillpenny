/* The /api/ routes */
#ifndef QP_API_H
#define QP_API_H
#include "platform.h"
/* body holds len bytes and a terminating NUL; it is JSON text except for /api/restore. */
void api(const char *path, const char *method, const char *body, size_t len);
#endif
