/* Small shared helpers: JSON escaping, money, dates, base64, secure random */
#ifndef QP_UTIL_H
#define QP_UTIL_H
#include "platform.h"
int secure_random(unsigned char *buf, size_t n);
void esc(const char *s, char *out, size_t cap);
long long money_minor(const char *s, int *ok);
int valid_date(const char *s);
int decode64(const char *src, unsigned char *out, size_t cap, size_t *size);
#endif
