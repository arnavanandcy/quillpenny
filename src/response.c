/* Per-request JSON response buffer */
#include "app.h"

/* Per-request JSON response buffer. Each worker thread has its own buffer (TLS), so requests can run at the same time. */
TLS char response[1024 * 1024];
TLS size_t rp;
void resp_add(const char *s) {
    size_t n = strlen(s);
    if (rp + n + 1 < sizeof response) {
        memcpy(response + rp, s, n);
        rp += n;
        response[rp] = 0;
    }
}
void resp_addrow(sqlite3_stmt *q) {
    char a[8192], b[8192], c[8192], d[8192];
    esc((const char *)sqlite3_column_text(q, 1), a, sizeof a);
    esc((const char *)sqlite3_column_text(q, 2), b, sizeof b);
    esc((const char *)sqlite3_column_text(q, 4), c, sizeof c);
    esc((const char *)sqlite3_column_text(q, 5), d, sizeof d);
    char line[34000];
    snprintf(line, sizeof line, "{\"id\":%lld,\"date\":\"%s\",\"description\":\"%s\",\"type\":\"%s\",\"category\":\"%s\",\"amount_minor\":%lld,\"notes\":\"%s\",\"source\":\"%s\"}", sqlite3_column_int64(q, 0), a, b, (const char *)sqlite3_column_text(q, 3), c, sqlite3_column_int64(q, 6), d, (const char *)sqlite3_column_text(q, 7));
    resp_add(line);
}
void resp_error(const char *message) {
    char e[2048];
    esc(message, e, sizeof e);
    snprintf(response, sizeof response, "{\"ok\":false,\"error\":\"%s\"}", e);
    rp = strlen(response);
}
void resp_ok(void) {
    strcpy(response, "{\"ok\":true}");
    rp = strlen(response);
}
