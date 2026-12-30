/* HTTP server: request parsing, security checks, worker pool */
#include "app.h"

#define MAX_HEAD (64 * 1024)
#define MAX_BODY (12L * 1024 * 1024) /* /api/restore accepts RESTORE_MAX */
#define POOL_THREADS 8               /* requests served at the same time */
#define QUEUE_CAP 64                 /* accepted connections waiting for a free thread */
#define SOCKET_TIMEOUT_S 30

static void sendres(int fd, int status, const char *type, const char *data, size_t len) {
    char head[512];
    int n = snprintf(head, sizeof head, "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n", status, status == 200 ? "OK" : "Error", type, len);
    send(fd, head, n, 0);
    size_t pos = 0;
    while (pos < len) {
        int k = send(fd, data + pos, (int)(len - pos > 32768 ? 32768 : len - pos), 0);
        if (k <= 0) break;
        pos += k;
    }
}
/* Header lookup: case-insensitive name, only inside the header block (never the body). Returns the start of the value or NULL. */
static const char *header_value(const char *req, const char *end, const char *name) {
    size_t nl = strlen(name);
    const char *p = strstr(req, "\r\n");
    while (p && p < end) {
        p += 2;
        size_t i = 0;
        while (i < nl && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)name[i])) i++;
        if (i == nl && p[nl] == ':') {
            const char *v = p + nl + 1;
            while (*v == ' ' || *v == '\t') v++;
            return v;
        }
        p = strstr(p, "\r\n");
    }
    return NULL;
}
/* Does the header value (which ends at CR, LF or NUL) equal want exactly? */
static int header_is(const char *v, const char *want) {
    size_t n = strlen(want);
    return v && !strncmp(v, want, n) && (v[n] == 0 || v[n] == '\r' || v[n] == '\n');
}
/* The session token must match exactly; the comparison time does not depend on where the first difference is. */
static int token_ok(const char *v) {
    if (!v) return 0;
    size_t n = strlen(token), i = 0;
    unsigned diff = 0;
    for (; i < n; i++) {
        if (!v[i] || v[i] == '\r' || v[i] == '\n') return 0;
        diff |= (unsigned)((unsigned char)v[i] ^ (unsigned char)token[i]);
    }
    return diff == 0 && (v[n] == 0 || v[n] == '\r' || v[n] == '\n' || v[n] == ' ' || v[n] == '\t');
}
static void handle(int fd) {
    char *req = malloc(MAX_HEAD + 1);
    if (!req) return;
    size_t used = 0;
    int n;
    char *end = NULL;
    while (used < MAX_HEAD && (n = recv(fd, req + used, (int)(MAX_HEAD - used), 0)) > 0) {
        used += n;
        req[used] = 0;
        end = strstr(req, "\r\n\r\n");
        if (end) break;
    }
    if (!end) {
        sendres(fd, 400, "text/plain", "Invalid request", 15);
        free(req);
        return;
    }
    size_t headerlen = (size_t)(end + 4 - req);
    char method[12] = {0}, path[512] = {0};
    sscanf(req, "%11s %511s", method, path);
    const char *cl = header_value(req, end, "Content-Length");
    long length = cl ? atol(cl) : 0;
    if (length < 0 || length > (!strcmp(path, "/api/restore") ? RESTORE_MAX : MAX_BODY)) {
        sendres(fd, 413, "text/plain", "Request too large", 17);
        free(req);
        return;
    }
    size_t total = headerlen + (size_t)length;
    if (total > MAX_HEAD) { /* grow to the exact size of this request */
        char *grown = realloc(req, total + 1);
        if (!grown) {
            sendres(fd, 413, "text/plain", "Request too large", 17);
            free(req);
            return;
        }
        req = grown;
        end = req + headerlen - 4;
    }
    while (used < total && (n = recv(fd, req + used, (int)(total - used), 0)) > 0) used += n;
    req[used] = 0;
    if (used < headerlen + (size_t)length) {
        sendres(fd, 400, "text/plain", "Incomplete request", 18);
        free(req);
        return;
    }
    char *body = req + headerlen;
    body[length] = 0;
    char *query = strchr(path, '?');
    if (query) *query = 0;
    {
        char want[64];
        const char *hv = header_value(req, end, "Host");
        int hok = 1;
        if (hv) {
            snprintf(want, sizeof want, "127.0.0.1:%d", server_port);
            hok = header_is(hv, want);
            if (!hok) {
                snprintf(want, sizeof want, "localhost:%d", server_port);
                hok = header_is(hv, want);
            }
        }
        if (!hok) {
            const char *m = "{\"error\":\"Host not allowed\"}";
            sendres(fd, 403, "application/json", m, strlen(m));
            free(req);
            return;
        }
    }
    if (!strncmp(path, "/api/", 5)) {
        const char *ov = header_value(req, end, "Origin");
        if (ov) {
            char want[64];
            snprintf(want, sizeof want, "http://127.0.0.1:%d", server_port);
            int ook = header_is(ov, want);
            if (!ook) {
                snprintf(want, sizeof want, "http://localhost:%d", server_port);
                ook = header_is(ov, want);
            }
            if (!ook) {
                const char *m = "{\"error\":\"Cross-origin access denied\"}";
                sendres(fd, 403, "application/json", m, strlen(m));
                free(req);
                return;
            }
        }
        if (strcmp(path, "/api/health") && !token_ok(header_value(req, end, "X-Quillpenny-Token"))) {
            const char *m = "{\"error\":\"Request token missing\"}";
            sendres(fd, 403, "application/json", m, strlen(m));
            free(req);
            return;
        }
        sb_free(&resp_blob);
        api(path, method, body, (size_t)length);
        if (resp_blob.p) sendres(fd, 200, resp_type, resp_blob.p, resp_blob.n);
        else sendres(fd, 200, "application/json", response, strlen(response));
        sb_free(&resp_blob);
    } else {
        const char *filename = !strcmp(path, "/") ? "index.html" : path + 1;
        if (strstr(filename, "..") || strchr(filename, '\\')) {
            sendres(fd, 403, "text/plain", "Forbidden", 9);
            free(req);
            return;
        }
        char full[1300];
        int pathlen = snprintf(full, sizeof full, "%s/web/%s", root, filename);
        if (pathlen < 0 || (size_t)pathlen >= sizeof full) {
            sendres(fd, 414, "text/plain", "Path too long", 13);
            free(req);
            return;
        }
        FILE *fp = fopen(full, "rb");
        if (!fp) {
            sendres(fd, 404, "text/plain", "Not found", 9);
            free(req);
            return;
        }
        fseek(fp, 0, SEEK_END);
        long size = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        if (size < 0 || size > 8 * 1024 * 1024) {
            fclose(fp);
            sendres(fd, 413, "text/plain", "File too large", 14);
            free(req);
            return;
        }
        char *content = malloc(size + 1);
        if (content) {
            size_t got = fread(content, 1, (size_t)size, fp);
            if (got != (size_t)size) {
                free(content);
                fclose(fp);
                sendres(fd, 500, "text/plain", "Read error", 10);
                free(req);
                return;
            }
            const char *mime = strstr(filename, ".css")    ? "text/css"
                               : strstr(filename, ".json") ? "application/json"
                               : strstr(filename, ".js")   ? "application/javascript"
                               : strstr(filename, ".csv")  ? "text/csv; charset=utf-8"
                                                           : "text/html; charset=utf-8";
            sendres(fd, 200, mime, content, size);
            free(content);
        }
        fclose(fp);
    }
    free(req);
}

/* ------------------------------------------------------------------ worker pool
   The accept loop hands each connection to a fixed pool of threads. Every thread owns its SQLite connection and its
   response buffer (thread-local), so requests never share mutable state except through SQLite itself (WAL mode,
   busy timeout), the AI settings (ai_cfg_lock) and the import lock (uni_lock). */
static int q_fd[QUEUE_CAP];
static int q_head, q_count;
static plat_mutex_t q_mu;
static plat_cond_t q_not_empty, q_not_full;

static void set_socket_timeouts(int fd) {
#ifdef _WIN32
    DWORD ms = SOCKET_TIMEOUT_S * 1000;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char *)&ms, sizeof ms);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, (const char *)&ms, sizeof ms);
#else
    struct timeval tv = {SOCKET_TIMEOUT_S, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#endif
}
static void pool_worker(void *arg) {
    (void)arg;
    db_open_thread();
    for (;;) {
        plat_mutex_lock(&q_mu);
        while (q_count == 0) plat_cond_wait(&q_not_empty, &q_mu);
        int fd = q_fd[q_head];
        q_head = (q_head + 1) % QUEUE_CAP;
        q_count--;
        plat_cond_signal(&q_not_full);
        plat_mutex_unlock(&q_mu);
        handle(fd);
        CLOSE(fd);
    }
}
/* Runs forever: accepts connections and queues them for the pool. */
void http_serve(int listen_fd) {
    plat_mutex_init(&q_mu);
    plat_cond_init(&q_not_empty);
    plat_cond_init(&q_not_full);
    int started = 0;
    for (int i = 0; i < POOL_THREADS; i++)
        if (plat_thread(pool_worker, NULL)) started++;
    if (!started) { /* could not create any thread: serve one request at a time */
        fprintf(stderr, "WARNING: could not start worker threads; serving one request at a time.\n");
        db_open_thread();
        for (;;) {
            struct sockaddr_in peer;
            socklen_t len = sizeof peer;
            int fd = (int)accept(listen_fd, (struct sockaddr *)&peer, &len);
            if (fd < 0) continue;
            set_socket_timeouts(fd);
            handle(fd);
            CLOSE(fd);
        }
    }
    for (;;) {
        struct sockaddr_in peer;
        socklen_t len = sizeof peer;
        int fd = (int)accept(listen_fd, (struct sockaddr *)&peer, &len);
        if (fd < 0) continue;
        set_socket_timeouts(fd);
        plat_mutex_lock(&q_mu);
        while (q_count == QUEUE_CAP) plat_cond_wait(&q_not_full, &q_mu);
        q_fd[(q_head + q_count) % QUEUE_CAP] = fd;
        q_count++;
        plat_cond_signal(&q_not_empty);
        plat_mutex_unlock(&q_mu);
    }
}
