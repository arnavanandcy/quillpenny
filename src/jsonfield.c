/* Small JSON field reader for request bodies and settings files */
#include "app.h"

/* Small JSON field reader for the request bodies and settings files of this local server.
   It is not a general JSON parser, but it is hardened for the way it is used:
   - string aware: a key is only recognised as a quoted string followed by ':' outside any string value,
     so text inside a value (for example a transaction description) can never be mistaken for a key;
   - a top-level key wins over a key of the same name nested deeper;
   - every escape is decoded (\n \r \t \b \f \" \\ \/ and \uXXXX with surrogate pairs, encoded as UTF-8);
     a \u0000 is dropped, a lone surrogate becomes U+FFFD;
   - the output is always NUL-terminated and never longer than the buffer (a longer value is cut);
   - object and array values are not returned (empty string). */
static int jf_hex4(const char *p, unsigned *out) {
    unsigned v = 0;
    for (int i = 0; i < 4; i++) {
        unsigned char c = (unsigned char)p[i];
        unsigned d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return 0;
        v = (v << 4) | d;
    }
    *out = v;
    return 1;
}
static const char *jf_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}
/* p points just after an opening quote. Returns the position after the closing quote, or NULL when unterminated. */
static const char *jf_string_end(const char *p) {
    while (*p) {
        if (*p == '\\') {
            if (!p[1]) return NULL;
            p += 2;
            continue;
        }
        if (*p == '"') return p + 1;
        p++;
    }
    return NULL;
}
char *field(const char *json, const char *key, char *out, size_t cap) {
    if (!out || cap == 0) return out;
    out[0] = 0;
    if (!json || !key) return out;
    size_t kl = strlen(key);
    const char *best = NULL, *p = json;
    int depth = 0;
    while (*p) {
        char c = *p;
        if (c == '{' || c == '[') {
            depth++;
            p++;
            continue;
        }
        if (c == '}' || c == ']') {
            if (depth > 0) depth--;
            p++;
            continue;
        }
        if (c == '"') {
            const char *s = p + 1, *e = jf_string_end(s);
            if (!e) break;
            const char *q = jf_ws(e);
            if (*q == ':' && (size_t)(e - 1 - s) == kl && memcmp(s, key, kl) == 0) {
                const char *v = jf_ws(q + 1);
                if (depth <= 1) {
                    best = v;
                    break;
                }
                if (!best) best = v;
            }
            p = e;
            continue;
        }
        p++;
    }
    if (!best) return out;
    const char *v = best;
    size_t j = 0;
    if (*v == '"') {
        v++;
        while (*v && *v != '"' && j + 1 < cap) {
            if (*v != '\\') {
                out[j++] = *v++;
                continue;
            }
            v++;
            char c = *v;
            if (!c) break;
            v++;
            if (c == 'n') out[j++] = '\n';
            else if (c == 'r') out[j++] = '\r';
            else if (c == 't') out[j++] = '\t';
            else if (c == 'b') out[j++] = '\b';
            else if (c == 'f') out[j++] = '\f';
            else if (c == 'u') {
                unsigned cp;
                if (!jf_hex4(v, &cp)) {
                    out[j++] = 'u';
                    continue;
                }
                v += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    unsigned lo;
                    if (v[0] == '\\' && v[1] == 'u' && jf_hex4(v + 2, &lo) && lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        v += 6;
                    } else cp = 0xFFFD;
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) cp = 0xFFFD;
                if (cp == 0) continue;
                if (cp < 0x80) out[j++] = (char)cp;
                else if (cp < 0x800) {
                    if (j + 2 >= cap) break;
                    out[j++] = (char)(0xC0 | (cp >> 6));
                    out[j++] = (char)(0x80 | (cp & 63));
                } else if (cp < 0x10000) {
                    if (j + 3 >= cap) break;
                    out[j++] = (char)(0xE0 | (cp >> 12));
                    out[j++] = (char)(0x80 | ((cp >> 6) & 63));
                    out[j++] = (char)(0x80 | (cp & 63));
                } else {
                    if (j + 4 >= cap) break;
                    out[j++] = (char)(0xF0 | (cp >> 18));
                    out[j++] = (char)(0x80 | ((cp >> 12) & 63));
                    out[j++] = (char)(0x80 | ((cp >> 6) & 63));
                    out[j++] = (char)(0x80 | (cp & 63));
                }
            } else out[j++] = c; /* \" \\ \/ and any unknown escape: the character itself */
        }
        out[j] = 0;
    } else if (*v != '{' && *v != '[') {
        while (*v && *v != ',' && *v != '}' && *v != ']' && !isspace((unsigned char)*v) && j + 1 < cap) out[j++] = *v++;
        out[j] = 0;
    }
    return out;
}
