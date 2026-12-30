/* Random-input fuzz of the generic statement parser. Run under AddressSanitizer/UBSan: see `make check-c`.
   Checks that nothing crashes and that every row marked valid has a real date and a positive amount. */
#include "../src/app.h"
static unsigned long long rs = 88172645463325252ULL;
static unsigned rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (unsigned)(rs >> 11); }
static const char *PIECES[] = {"01/02/2026", "2026-11-13", "13 Nov 2026", "Nov 13, 2026", "1,234.50", "99.99 Cr", "(45.00)", "-12.30", "+5.00", "$7.00", "Rs. 10,00,000.00",
    "UPI/123456789012/SWIGGY", "Dr", "Cr", "Balance", "Withdrawal", "Deposit", "Date", "Narration", "Ref No", "\t", "|", "NEFT", "IMPS", "9999999999999999999", "0.00", "31/02/2026", "1.200.000", "850", "12,400", "1.234,56", "1'000.00", "00/00/0000"};
int main(void) {
    URow *rows = malloc(sizeof(URow) * UNI_MAX_ROWS); UReport rep; long long total = 0, valid = 0;
    for (int it = 0; it < 6000; it++) {
        size_t cap = (size_t)1 << (8 + rnd() % 10); char *b = calloc(1, cap + 8); size_t n = 0; int mode = rnd() % 4;
        while (n + 80 < cap) {
            if (mode == 0) { b[n++] = (char)(rnd() % 256); }
            else { const char *p = PIECES[rnd() % (sizeof PIECES / sizeof *PIECES)]; size_t l = strlen(p); if (n + l + 4 >= cap) break; memcpy(b + n, p, l); n += l; int sep = rnd() % 6; b[n++] = sep < 3 ? ' ' : sep < 5 ? '\n' : '\t'; }
        }
        b[n] = 0;
        UOpts o = {-1, 1, it % 2}; /* every other round reads whole-number currencies */
        int c = uni_parse_generic_opts(b, rows, UNI_MAX_ROWS, &rep, &o);
        if (c > 0) { uni_assign_identity(rows, c, "generic"); for (int i = 0; i < c; i++) { total++; URow *r = &rows[i]; if (r->valid) { valid++; if (!valid_date(r->date) || r->paise <= 0) { printf("BAD VALID ROW: %s %lld\n", r->date, r->paise); return 1; } } } }
        free(b);
    }
    size_t big = 2000000; char *g = malloc(big + 1); size_t n = 0;
    while (n + 40 < big) n += (size_t)sprintf(g + n, "01/02/2026 ROW %d 1.00 Dr\n", (int)(n / 10));
    g[n] = 0; int c = uni_parse_generic(g, rows, UNI_MAX_ROWS, &rep); printf("big input rows=%d\n", c);
    memset(g, '9', big); g[big] = 0; c = uni_parse_generic(g, rows, UNI_MAX_ROWS, &rep); printf("one huge line rows=%d\n", c);
    printf("PASS: parser fuzz (rows=%lld valid=%lld)\n", total, valid); return 0;
}
