/* Growable text buffer for responses that do not fit the fixed one (exports, long lists) */
#ifndef QP_SBUF_H
#define QP_SBUF_H
#include "platform.h"
typedef struct {
    char *p;
    size_t n, cap;
    int failed; /* out of memory: later writes are ignored */
} SBuf;
void sb_addn(SBuf *b, const char *s, size_t len);
void sb_add(SBuf *b, const char *s);
#if defined(__GNUC__) && !defined(_WIN32)
__attribute__((format(printf, 2, 3)))
#endif
void
sb_addf(SBuf *b, const char *fmt, ...);
/* A JSON string literal, quotes included. */
void sb_json(SBuf *b, const char *s);
void sb_free(SBuf *b);
#endif
