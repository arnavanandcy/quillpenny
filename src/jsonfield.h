/* Small JSON field reader for request bodies and settings files */
#ifndef QP_JSONFIELD_H
#define QP_JSONFIELD_H
#include "platform.h"
char *field(const char *json, const char *key, char *out, size_t cap);
#endif
