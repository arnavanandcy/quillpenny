/* Small shared helpers: JSON escaping, money, dates, base64, secure random */
#include "app.h"

/* Session token: 256 random bits from the operating system (BCrypt-class source on Windows, /dev/urandom elsewhere). */
int secure_random(unsigned char *buf, size_t n) {
#ifdef _WIN32
    HMODULE h = LoadLibraryA("advapi32.dll");
    if (!h) return 0;
    typedef BOOLEAN(WINAPI * rtl_random_t)(PVOID, ULONG);
    rtl_random_t f = (rtl_random_t)(void *)GetProcAddress(h, "SystemFunction036");
    int ok = f && f(buf, (ULONG)n);
    FreeLibrary(h);
    return ok;
#else
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f) return 0;
    size_t r = fread(buf, 1, n, f);
    fclose(f);
    return r == n;
#endif
}
void esc(const char *s, char *out, size_t cap) {
    size_t j = 0;
    for (size_t i = 0; s && s[i] && j + 8 < cap; i++) {
        unsigned char c = s[i];
        if (c == '"' || c == '\\') {
            out[j++] = '\\';
            out[j++] = c;
        } else if (c == '\n') {
            out[j++] = '\\';
            out[j++] = 'n';
        } else if (c == '\r') {
            out[j++] = '\\';
            out[j++] = 'r';
        } else if (c < 32) {
            j += snprintf(out + j, cap - j, "\\u%04x", c);
        } else out[j++] = c;
    }
    out[j] = 0;
}
long long money_minor(const char *s, int *ok) {
    *ok = 0;
    if (!s || !*s) return 0;
    while (isspace((unsigned char)*s)) s++;
    int sign = 1;
    if (*s == '-') {
        sign = -1;
        s++;
    } else if (*s == '+') s++;
    long long whole = 0, frac = 0;
    int n = 0;
    while (isdigit((unsigned char)*s) || *s == ',') {
        if (*s != ',') {
            if (whole > 9000000000000LL) return 0;
            whole = whole * 10 + (*s - '0');
            n++;
        }
        s++;
    }
    if (!n) return 0;
    if (*s == '.') {
        s++;
        if (!isdigit((unsigned char)*s)) return 0;
        frac = (*s++ - '0') * 10;
        if (isdigit((unsigned char)*s)) frac += *s++ - '0';
        if (isdigit((unsigned char)*s)) return 0;
    }
    while (isspace((unsigned char)*s)) s++;
    if (*s) return 0;
    *ok = 1;
    return sign * (whole * 100 + frac);
}
int valid_date(const char *s) {
    int y, m, d;
    if (strlen(s) != 10 || sscanf(s, "%4d-%2d-%2d", &y, &m, &d) != 3 || s[4] != '-' || s[7] != '-') return 0;
    if (y < 1900 || y > 2200 || m < 1 || m > 12 || d < 1) return 0;
    int days[] = {31, 28 + (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)), 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return d <= days[m - 1];
}
/* PDF text extraction delegates font decoding to Poppler pdftotext. The file
   bytes arrive base64 encoded to avoid the HTTP JSON parser corrupting binary. */
int decode64(const char *src, unsigned char *out, size_t cap, size_t *size) {
    const char *alpha = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned val = 0;
    int bits = -8;
    size_t n = 0;
    for (; *src; src++) {
        if (*src == '=') break;
        const char *p = strchr(alpha, *src);
        if (!p) return 0;
        val = (val << 6) | (unsigned)(p - alpha);
        bits += 6;
        if (bits >= 0) {
            if (n >= cap) return 0;
            out[n++] = (unsigned char)((val >> bits) & 255);
            bits -= 8;
        }
    }
    *size = n;
    return 1;
}
