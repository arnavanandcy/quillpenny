/* Growable text buffer for responses that do not fit the fixed one (exports, long lists) */
#include "app.h"
#include <stdarg.h>

void sb_addn(SBuf *b, const char *s, size_t len) {
    if (b->failed) return;
    if (b->n + len + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 4096;
        while (cap < b->n + len + 1) cap *= 2;
        char *p = realloc(b->p, cap);
        if (!p) {
            b->failed = 1;
            return;
        }
        b->p = p;
        b->cap = cap;
    }
    memcpy(b->p + b->n, s, len);
    b->n += len;
    b->p[b->n] = 0;
}
void sb_add(SBuf *b, const char *s) { sb_addn(b, s, strlen(s)); }
void sb_addf(SBuf *b, const char *fmt, ...) {
    char tmp[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof tmp) {
        b->failed = 1; /* callers only format short pieces; long text goes through sb_add */
        return;
    }
    sb_addn(b, tmp, (size_t)n);
}
void sb_json(SBuf *b, const char *s) {
    sb_add(b, "\"");
    for (; s && *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            char e[2] = {'\\', (char)c};
            sb_addn(b, e, 2);
        } else if (c < 32) sb_addf(b, "\\u%04x", c);
        else sb_addn(b, s, 1);
    }
    sb_add(b, "\"");
}
void sb_free(SBuf *b) {
    free(b->p);
    memset(b, 0, sizeof *b);
}
