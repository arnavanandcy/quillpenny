/* Mutation fuzz of the OFX/QIF/MT940/CAMT readers. Run under AddressSanitizer/UBSan: see `make check-c`.
   Arguments: seed files. Checks that nothing crashes and that every row marked valid has a real date and a positive amount. */
#include "../src/app.h"
static unsigned long long rs = 88172645463325252ULL;
static unsigned rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (unsigned)(rs >> 11); }
int main(int argc, char **argv) {
    static const char *P[] = {"<STMTTRN>", "</STMTTRN>", "<Ntry>", "</Ntry>", "<Amt Ccy=\"EUR\">", ":61:", ":86:", "?20", "?32", "^\n", "\n!Type:Bank\n", "&#1234567;", "&amp;", "<", ">", "\n-", ",", "RD", "D31/12/99"};
    URow *rows = malloc(sizeof(URow) * 2000); UReport rep; UOpts o = {-1, 1, 0}; char cur[4]; long long total = 0, valid = 0;
    for (int f = 1; f < argc; f++) {
        FILE *fp = fopen(argv[f], "rb"); if (!fp) { printf("missing %s\n", argv[f]); return 1; }
        char seed[20000]; size_t n = fread(seed, 1, sizeof seed - 1, fp); fclose(fp); seed[n] = 0;
        if (!fmt_detect(seed)) { printf("not recognised: %s\n", argv[f]); return 1; }
        for (int it = 0; it < 4000; it++) {
            size_t len = it % 3 ? n : 1 + rnd() % n; char *b = malloc(len + 1); memcpy(b, seed, len); b[len] = 0;
            for (unsigned k = rnd() % 12; k; k--) {
                size_t at = rnd() % len; if (rnd() % 2) { char c = (char)(1 + rnd() % 255); b[at] = c; }
                else { const char *p = P[rnd() % (sizeof P / sizeof *P)]; size_t l = strlen(p); if (at + l < len) memcpy(b + at, p, l); }
            }
            for (int fmt = FMT_OFX; fmt <= FMT_CAMT; fmt++) {
                char *w = malloc(len + 1); memcpy(w, b, len + 1); int c = fmt_parse(fmt, w, rows, 2000, &rep, &o, cur);
                for (int i = 0; i < c; i++) { total++; if (rows[i].valid) { valid++; if (!valid_date(rows[i].date) || rows[i].paise <= 0 || !rows[i].desc[0]) { printf("BAD VALID ROW\n"); return 1; } } }
                free(w);
            }
            free(b);
        }
    }
    free(rows); printf("PASS: format fuzz (rows=%lld valid=%lld)\n", total, valid); return 0;
}
