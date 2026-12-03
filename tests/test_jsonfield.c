/* Unit and fuzz test for the JSON field reader (src/jsonfield.h). Build with sanitizers: see `make check-c`. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "../src/jsonfield.h"
static int fails = 0;
#define EXPECT(json, key, want) do { char o[256]; field(json, key, o, sizeof o); if (strcmp(o, want)) { printf("FAIL %s:%d key %s: got [%s] want [%s]\n", __FILE__, __LINE__, key, o, want); fails++; } } while (0)
static unsigned long long rs = 88172645463325252ULL;
static unsigned rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (unsigned)(rs >> 11); }
int main(void) {
    EXPECT("{\"a\":\"x\",\"b\":\"y\"}", "b", "y");
    EXPECT("{ \"a\" : \"x\" , \"b\" : 12.50 }", "b", "12.50");
    EXPECT("{\"a\":true,\"b\":null}", "a", "true");
    EXPECT("{\"a\":1}", "missing", "");
    /* a value that equals a key name is not a key */
    EXPECT("{\"notes\":\"amount\",\"description\":\"Lunch\",\"amount\":\"5.00\"}", "amount", "5.00");
    EXPECT("{\"notes\":\"amount\",\"description\":\"Lunch\"}", "amount", "");
    /* a key inside a string value is not a key */
    EXPECT("{\"d\":\"x\\\",\\\"amount\\\":\\\"1\",\"amount\":\"9\"}", "amount", "9");
    EXPECT("{\"d\":\"say \\\"amount\\\": 1\"}", "amount", "");
    /* top-level beats nested; nested is used when there is no top-level key */
    EXPECT("{\"rows\":[{\"amount\":\"1\"}],\"amount\":\"2\"}", "amount", "2");
    EXPECT("{\"rows\":[{\"amount\":\"1\"}]}", "amount", "1");
    /* objects and arrays are not returned as values */
    EXPECT("{\"a\":{\"x\":1},\"b\":2}", "a", "");
    EXPECT("{\"a\":[1,2],\"b\":2}", "a", "");
    /* escapes */
    EXPECT("{\"a\":\"l1\\nl2\\tT\\r\\b\\f\\\"q\\\" \\\\ \\/\"}", "a", "l1\nl2\tT\r\b\f\"q\" \\ /");
    EXPECT("{\"a\":\"caf\\u00e9\"}", "a", "caf\xc3\xa9");
    EXPECT("{\"a\":\"\\u20ac5\"}", "a", "\xe2\x82\xac" "5");
    EXPECT("{\"a\":\"\\ud83d\\ude00!\"}", "a", "\xf0\x9f\x98\x80!");
    EXPECT("{\"a\":\"x\\ud83dy\"}", "a", "x\xef\xbf\xbd" "y");   /* lone high surrogate */
    EXPECT("{\"a\":\"x\\ude00y\"}", "a", "x\xef\xbf\xbd" "y");   /* lone low surrogate */
    EXPECT("{\"a\":\"x\\u0000y\"}", "a", "xy");                  /* NUL dropped */
    EXPECT("{\"a\":\"x\\uZZZZy\"}", "a", "xuZZZZy");             /* bad hex kept as text */
    /* broken input never crashes and never returns garbage */
    EXPECT("{\"a\":\"unterminated", "a", "unterminated");
    EXPECT("{\"a", "a", "");
    EXPECT("\"a\"", "a", "");
    EXPECT("", "a", "");
    EXPECT("{\"a\":\"x\\", "a", "x");
    /* buffer limits: truncation, NUL termination, multi-byte never split past the buffer */
    { char o[5]; field("{\"a\":\"abcdefgh\"}", "a", o, sizeof o); if (strcmp(o, "abcd")) { printf("FAIL truncate [%s]\n", o); fails++; } }
    { char o[3]; field("{\"a\":\"\\u20ac\"}", "a", o, sizeof o); if (strlen(o) >= sizeof o) { printf("FAIL multibyte overflow\n"); fails++; } }
    { char o[1]; field("{\"a\":\"x\"}", "a", o, sizeof o); if (o[0] != 0) { printf("FAIL cap 1\n"); fails++; } }
    { char o[1] = {'z'}; field(NULL, "a", o, 0); if (o[0] != 'z') { printf("FAIL cap 0 touched\n"); fails++; } }
    /* fuzz: random pieces of JSON and noise must never overflow or hang (run under AddressSanitizer) */
    static const char *P[] = {"{", "}", "[", "]", "\"", "\\", ":", ",", " ", "\n", "\"a\"", "\"b\"", "\\u", "\\ud83d", "\\ude00", "\\u00", "12.5", "true", "null", "\\\"", "\xc3\xa9", "\xff", "\\n"};
    for (int it = 0; it < 200000; it++) {
        char buf[600]; size_t n = 0; int pieces = 1 + (int)(rnd() % 40);
        for (int k = 0; k < pieces && n + 12 < sizeof buf; k++) { const char *s = P[rnd() % (sizeof P / sizeof *P)]; size_t l = strlen(s); memcpy(buf + n, s, l); n += l; }
        buf[n] = 0;
        char o[1 + rnd() % 24]; size_t cap = sizeof o;
        field(buf, (rnd() & 1) ? "a" : "b", o, cap);
        if (strlen(o) >= cap) { printf("FAIL fuzz: output not terminated\n"); fails++; break; }
    }
    if (fails) { printf("%d failure(s)\n", fails); return 1; }
    printf("PASS: json field reader\n"); return 0;
}
