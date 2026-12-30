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
void resp_error(const char *message) {
    sb_free(&resp_blob);
    char e[2048];
    esc(message, e, sizeof e);
    snprintf(response, sizeof response, "{\"ok\":false,\"error\":\"%s\"}", e);
    rp = strlen(response);
}
TLS SBuf resp_blob;
TLS const char *resp_type;
void resp_take(SBuf *b, const char *type) {
    sb_free(&resp_blob);
    resp_blob = *b;
    resp_type = type;
    memset(b, 0, sizeof *b);
}
void resp_ok(void) {
    strcpy(response, "{\"ok\":true}");
    rp = strlen(response);
}
