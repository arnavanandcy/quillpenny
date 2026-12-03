/* AI server connection: settings, HTTP client, probe, chat */
#include "app.h"

/* AI server connection. Default is the local model on 127.0.0.1:8766. The user may point it at another
   OpenAI-compatible server by IPv4 address (plain HTTP). Settings live in data/ai_settings.json. */
char ai_host[64] = "127.0.0.1", ai_key[256] = "";
_Atomic int ai_port = 8766, ai_context = 8192, ai_token_scale = 1, ai_thinking_ok = 1;
/* ai_host and ai_key are strings, so they are read and written under ai_cfg_lock(); the integers are atomic. */
static plat_mutex_t ai_cfg_mu;
void ai_cfg_init(void) { plat_mutex_init(&ai_cfg_mu); }
void ai_cfg_lock(void) { plat_mutex_lock(&ai_cfg_mu); }
void ai_cfg_unlock(void) { plat_mutex_unlock(&ai_cfg_mu); }
int ai_is_local(void) {
    ai_cfg_lock();
    int r = !strcmp(ai_host, "127.0.0.1");
    ai_cfg_unlock();
    return r;
}
/* Copy of the host for the calling thread (valid until its next call). */
const char *ai_host_snapshot(void) {
    static TLS char h[64];
    ai_cfg_lock();
    snprintf(h, sizeof h, "%s", ai_host);
    ai_cfg_unlock();
    return h;
}
int ai_has_key(void) {
    ai_cfg_lock();
    int r = *ai_key != 0;
    ai_cfg_unlock();
    return r;
}
int ai_norm_host(const char *in, char *out, size_t cap) {
    int a, b, c, d;
    char tail;
    if (!in || !*in) return 0;
    if (!strcmp(in, "localhost")) {
        snprintf(out, cap, "127.0.0.1");
        return 1;
    }
    if (sscanf(in, "%d.%d.%d.%d%c", &a, &b, &c, &d, &tail) != 4) return 0;
    if (a < 0 || a > 255 || b < 0 || b > 255 || c < 0 || c > 255 || d < 0 || d > 255 || (a == 0 && b == 0 && c == 0 && d == 0)) return 0;
    snprintf(out, cap, "%d.%d.%d.%d", a, b, c, d);
    return 1;
}
int ai_key_ok(const char *k) {
    size_t n = strlen(k);
    if (n > 200) return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)k[i];
        if (c < 0x21 || c > 0x7e || c == '"' || c == '\\') return 0;
    }
    return 1;
}
static void ai_cfg_path(char *out, size_t cap) {
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", data_path);
    char *s1 = strrchr(dir, '/'), *s2 = strrchr(dir, '\\');
    char *cut = s1 > s2 ? s1 : s2;
    if (cut) {
        *cut = 0;
        snprintf(out, cap, "%s/ai_settings.json", dir);
    } else snprintf(out, cap, "ai_settings.json");
}
void ai_cfg_load(void) {
    char p[1100], buf[2048] = {0}, h[64], hn[64], pt[16], cx[16], k[260];
    ai_cfg_path(p, sizeof p);
    FILE *f = fopen(p, "rb");
    if (!f) return;
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    buf[n] = 0;
    fclose(f);
    field(buf, "host", h, sizeof h);
    if (ai_norm_host(h, hn, sizeof hn)) snprintf(ai_host, sizeof ai_host, "%s", hn);
    field(buf, "port", pt, sizeof pt);
    if (atoi(pt) >= 1 && atoi(pt) <= 65535) ai_port = atoi(pt);
    field(buf, "context", cx, sizeof cx);
    if (atoi(cx) >= 2048 && atoi(cx) <= 65536) ai_context = atoi(cx);
    field(buf, "api_key", k, sizeof k);
    if (ai_key_ok(k)) snprintf(ai_key, sizeof ai_key, "%s", k);
    {
        char ts[8];
        field(buf, "token_scale", ts, sizeof ts);
        int v = atoi(ts);
        if (v == 1 || v == 2 || v == 4) ai_token_scale = v;
    }
}
int ai_cfg_save(void) {
    char p[1100];
    ai_cfg_path(p, sizeof p);
    FILE *f = fopen(p, "wb");
    if (!f) return 0;
    fprintf(f, "{\"host\":\"%s\",\"port\":%d,\"context\":%d,\"token_scale\":%d,\"api_key\":\"%s\"}\n", ai_host, ai_port, ai_context, ai_token_scale, ai_key);
    return fclose(f) == 0;
}
/* The Windows helper script reads its port and context size from the environment. */
void ai_env_apply(void) {
    char v[16];
#ifdef _WIN32
    snprintf(v, sizeof v, "%d", ai_port);
    SetEnvironmentVariableA("QUILLPENNY_PORT", v);
    snprintf(v, sizeof v, "%d", ai_context);
    SetEnvironmentVariableA("QUILLPENNY_CONTEXT", v);
#else
    snprintf(v, sizeof v, "%d", ai_port);
    setenv("QUILLPENNY_PORT", v, 1);
    snprintf(v, sizeof v, "%d", ai_context);
    setenv("QUILLPENNY_CONTEXT", v, 1);
#endif
}
#ifndef _WIN32
/* Linux and macOS: run tools/start_ai.sh detached (fixed path, no user input in the command). Returns 0 if the script is missing. */
int ai_spawn_local(void) {
    char script[1300];
    snprintf(script, sizeof script, "%s/tools/start_ai.sh", root);
    if (access(script, R_OK) != 0) return 0;
    ai_env_apply();
    pid_t p = fork();
    if (p < 0) return 0;
    if (p == 0) {
        pid_t g = fork();
        if (g < 0) _exit(1);
        if (g > 0) _exit(0);
        setsid();
        for (int fd = 3; fd < 1024; fd++) close(fd); /* do not leak the listening socket to the model server */
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) {
            dup2(nul, 0);
            dup2(nul, 1);
            dup2(nul, 2);
            if (nul > 2) close(nul);
        }
        execl("/bin/sh", "sh", script, (char *)NULL);
        _exit(127);
    }
    int st = 0;
    waitpid(p, &st, 0);
    return 1;
}
#endif
/* HTTP client for the AI server (loopback by default). */
static int llama_http_t(const char *route, const char *payload, char *out, size_t cap, int *status, int timeout_s) {
    char snap_host[64], snap_key[256];
    int snap_port;
    ai_cfg_lock();
    snprintf(snap_host, sizeof snap_host, "%s", ai_host);
    snprintf(snap_key, sizeof snap_key, "%s", ai_key);
    snap_port = ai_port;
    ai_cfg_unlock();
    int fd = (int)socket(AF_INET, SOCK_STREAM, 0);
#ifdef _WIN32
    if (fd == (int)INVALID_SOCKET) return 0;
#else
    if (fd < 0) return 0;
#endif
#ifdef _WIN32
    DWORD ms = (!strcmp(route, "/health") ? 2500 : (timeout_s > 0 ? timeout_s : 180) * 1000);
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char *)&ms, sizeof ms);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, (const char *)&ms, sizeof ms);
#else
    struct timeval tv = {!strcmp(route, "/health") ? 2 : (timeout_s > 0 ? timeout_s : 180), 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#endif
    struct sockaddr_in dest = {0};
    dest.sin_family = AF_INET;
    dest.sin_port = htons((unsigned short)snap_port);
    dest.sin_addr.s_addr = inet_addr(snap_host);
    if (connect(fd, (struct sockaddr *)&dest, sizeof dest) != 0) {
        CLOSE(fd);
        return 0;
    }
    const char *verb = payload ? "POST" : "GET";
    char hdr[1024], auth[300] = "";
    size_t bodylen = payload ? strlen(payload) : 0;
    if (*snap_key) snprintf(auth, sizeof auth, "Authorization: Bearer %s\r\n", snap_key);
    int hn = snprintf(hdr, sizeof hdr, "%s %s HTTP/1.1\r\nHost: %s:%d\r\n%sContent-Type: application/json\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", verb, route, snap_host, snap_port, auth, bodylen);
    if (send(fd, hdr, hn, 0) != hn) {
        CLOSE(fd);
        return 0;
    }
    if (payload) {
        size_t sent = 0;
        while (sent < bodylen) {
            int n = send(fd, payload + sent, (int)(bodylen - sent), 0);
            if (n <= 0) {
                CLOSE(fd);
                return 0;
            }
            sent += n;
        }
    }
    size_t used = 0;
    while (used + 1 < cap) {
        int n = recv(fd, out + used, (int)((cap - used - 1) > 16384 ? 16384 : (cap - used - 1)), 0);
        if (n <= 0) break;
        used += n;
    }
    out[used] = 0;
    CLOSE(fd);
    char *sep = strstr(out, "\r\n\r\n");
    if (!sep) return 0;
    int code = 0;
    sscanf(out, "HTTP/%*s %d", &code);
    if (status) *status = code;
    size_t skip = (size_t)(sep + 4 - out);
    memmove(out, out + skip, used - skip + 1);
    return 1;
}
static int llama_http(const char *route, const char *payload, char *out, size_t cap, int *status) { return llama_http_t(route, payload, out, cap, status, 0); }
/* Chat request with two compatibility steps. (1) Requests ask the model not to think (enable_thinking=false). Servers that reject
   that field answer 4xx; the request is repeated without it and the choice is remembered until the AI settings change.
   (2) The answer-length limit in the payload is multiplied by the user's "answer length" setting (1, 2 or 4). */
static const char AI_THINK_FIELD[] = ",\"chat_template_kwargs\":{\"enable_thinking\":false}";
int llama_chat_t(const char *payload, char *out, size_t cap, int *status, int timeout_s) {
    size_t n = strlen(payload), fl = strlen(AI_THINK_FIELD);
    char *buf = (char *)malloc(n + 64);
    if (!buf) return 0;
    int had = strstr(payload, AI_THINK_FIELD) != NULL, r = 0;
    for (int attempt = 0; attempt < 2; attempt++) {
        const char *k = strstr(payload, AI_THINK_FIELD);
        size_t o = 0;
        if (k && !ai_thinking_ok) {
            memcpy(buf, payload, (size_t)(k - payload));
            o = (size_t)(k - payload);
            memcpy(buf + o, k + fl, n - (size_t)(k - payload) - fl + 1);
        } else memcpy(buf, payload, n + 1);
        char *m = strstr(buf, "\"max_tokens\":");
        if (m && ai_token_scale > 1) {
            char *d = m + 13, *e;
            long v = strtol(d, &e, 10);
            if (v > 0 && v <= 100000) {
                char num[16];
                int nl = snprintf(num, sizeof num, "%ld", v * ai_token_scale);
                memmove(d + nl, e, strlen(e) + 1);
                memcpy(d, num, (size_t)nl);
            }
        }
        r = llama_http_t("/v1/chat/completions", buf, out, cap, status, timeout_s);
        if (r && status && *status >= 400 && *status < 500 && had && ai_thinking_ok) {
            ai_thinking_ok = 0;
            continue;
        }
        break;
    }
    free(buf);
    return r;
}
/* Probe the AI server. Returns 0 unreachable, 1 reachable but still loading, 2 ready. Fills the model id when ready.
   llama.cpp answers /health; other OpenAI-compatible servers (Ollama, LM Studio) have no /health, so /v1/models is the fallback. */
int ai_probe(char *model, size_t mcap) {
    char r[4096], mj[8192];
    int st = 0, ms = 0;
    if (model && mcap) model[0] = 0;
    int h = llama_http("/health", NULL, r, sizeof r, &st);
    if (!h) return 0;
    int ready = (st == 200 && (strstr(r, "ok") || strstr(r, "ready")));
    int models = 0;
    if (ready || st == 404 || st == 401 || st == 403 || st == 405) { models = llama_http("/v1/models", NULL, mj, sizeof mj, &ms) && ms == 200; }
    if (models && model && mcap) {
        field(mj, "id", model, mcap);
        if (!*model) field(mj, "name", model, mcap);
    }
    if (ready) return 2;
    if (models && (st == 404 || st == 405)) return 2;
    return 1;
}
/* Robustly locate the final answer in llama.cpp chat completions. Reasoning
   models may return content:null with reasoning_content populated when max_tokens
   is exhausted. That is a failed final answer, not a successful report. */
int model_content(const char *json, char *out, size_t cap) {
    const char *choices = strstr(json, "\"choices\"");
    if (!choices) return 0;
    const char *message = strstr(choices, "\"message\"");
    if (!message) return 0;
    const char *p = strstr(message, "\"content\"");
    if (!p) return 0;
    p = strchr(p, ':');
    if (!p) return 0;
    p++;
    while (isspace((unsigned char)*p)) p++;
    if (*p != '\"') return 0;
    p++;
    size_t n = 0;
    while (*p && n + 5 < cap) {
        unsigned char c = (unsigned char)*p++;
        if (c == '\"') {
            out[n] = 0;
            return n > 0;
        }
        if (c == '\\') {
            c = (unsigned char)*p++;
            if (!c) return 0;
            if (c == 'n') c = '\n';
            else if (c == 'r') c = '\r';
            else if (c == 't') c = '\t';
            else if (c == 'u') {
                unsigned cp = 0;
                for (int i = 0; i < 4; i++) {
                    char h = *p++;
                    if (!h) return 0;
                    cp = (cp << 4) + (h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10
                                                                   : h >= 'A' && h <= 'F'   ? h - 'A' + 10
                                                                                            : 0);
                }
                if (cp < 128) c = (unsigned char)cp;
                else if (cp < 2048) {
                    out[n++] = (char)(0xc0 | (cp >> 6));
                    c = (unsigned char)(0x80 | (cp & 63));
                } else {
                    out[n++] = (char)(0xe0 | (cp >> 12));
                    out[n++] = (char)(0x80 | ((cp >> 6) & 63));
                    c = (unsigned char)(0x80 | (cp & 63));
                }
            } else if (c != '\"' && c != '\\' && c != '/') return 0;
        }
        out[n++] = (char)c;
    }
    return 0;
}
