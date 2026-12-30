/* Universal statement parser (pure C: no database, no network) */
#include "app.h"

/* Quillpenny V7.9 - Universal statement parser (pure C, no database, no network).

   Turns extracted statement text (pdftotext -layout output or plain text) into
   canonical rows: ISO date, integer paise, direction, running balance, source
   reference, page number and an explicit confidence/review reason.

   Design rules (see docs/V7_9_UNIVERSAL_IMPORT.md):
   - The C code is the only authority for dates, amounts and balances.
   - A direction is only trusted when column position, an explicit tag, or the
     running-balance arithmetic supports it; contradictions are held for review.
   - Nothing here decides that an unknown payment is income or expense. */

static int uni_strncasecmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        int x = tolower((unsigned char)a[i]), y = tolower((unsigned char)b[i]);
        if (x != y) return x - y;
        if (!x) return 0;
    }
    return 0;
}
static int uni_strcasecmp(const char *a, const char *b) {
    for (;; a++, b++) {
        int x = tolower((unsigned char)*a), y = tolower((unsigned char)*b); // NOLINT(clang-analyzer-security.ArrayBound)
        if (x != y) return x - y;
        if (!x) return 0;
    }
}
#define UNI_MAX_TOK 12
static TLS int uni_whole = 0; /* see UOpts.whole */

/* ------------------------------------------------------------------ helpers */
static int uni_ci_starts(const char *s, const char *w) {
    while (*w) {
        if (tolower((unsigned char)*s) != tolower((unsigned char)*w)) return 0;
        s++;
        w++;
    }
    return 1;
}
const char *uni_ci_find(const char *h, const char *n) {
    if (!*n) return h;
    for (; *h; h++)
        if (uni_ci_starts(h, n)) return h;
    return NULL;
}
/* whole-word, case-insensitive match of w at p inside line */
static int uni_word_at(const char *line, const char *p, const char *w) {
    size_t n = strlen(w);
    if (!uni_ci_starts(p, w)) return 0;
    if (p > line && isalnum((unsigned char)p[-1])) return 0;
    if (isalnum((unsigned char)p[n])) return 0;
    return 1;
}
static const char *uni_find_word(const char *line, const char *w) {
    for (const char *p = line; *p; p++)
        if (uni_word_at(line, p, w)) return p;
    return NULL;
}
uint64_t uni_fnv(uint64_t h, const char *s) {
    while (*s) {
        h ^= (unsigned char)*s++;
        h *= 1099511628211ULL;
    }
    return h;
}

/* Replace characters that break column arithmetic: the rupee, pound, euro and yen signs become '$' (one cell wide,
   like the glyph), a typographic minus becomes '-', NBSP becomes a space; control chars -> space. */
void uni_normalize_line(char *s) {
    char *w = s;
    for (char *r = s; *r; r++) {
        unsigned char c = (unsigned char)*r;
        if (c == 0xe2 && (unsigned char)r[1] == 0x82 && (unsigned char)r[2] == 0xb9) {
            *w++ = '$';
            r += 2;
        } else if (c == 0xe2 && (unsigned char)r[1] == 0x82 && (unsigned char)r[2] >= 0xa0 && (unsigned char)r[2] <= 0xbf) { /* euro, won, rouble, lira, naira, peso... */
            *w++ = '$';
            r += 2;
        } else if (c == 0xe2 && (unsigned char)r[1] == 0x88 && (unsigned char)r[2] == 0x92) { /* minus sign */
            *w++ = '-';
            r += 2;
        } else if (c == 0xe2 && (unsigned char)r[1] == 0x80 && (unsigned char)r[2] == 0xaf) { /* narrow no-break space */
            *w++ = ' ';
            r += 2;
        } else if (c == 0xc2 && ((unsigned char)r[1] == 0xa3 || (unsigned char)r[1] == 0xa5)) { /* pound, yen */
            *w++ = '$';
            r += 1;
        } else if (c == 0xc2 && (unsigned char)r[1] == 0xa0) {
            *w++ = ' ';
            r += 1;
        } else if (c == '\t') *w++ = ' ';
        else if (c < 32 && c != '\f') *w++ = ' ';
        else *w++ = (char)c;
    }
    *w = 0;
}

/* --------------------------------------------------------------------- dates */
static const char *UNI_MON[12] = {"january", "february", "march", "april", "may", "june", "july",
                                  "august", "september", "october", "november", "december"};
static int uni_month_at(const char *s, int *len) {
    int L = 0;
    while (isalpha((unsigned char)s[L]) && L < 12) L++;
    if (L < 3 || L > 9) return 0;
    for (int i = 0; i < 12; i++) {
        size_t full = strlen(UNI_MON[i]);
        if (L == 3 && !uni_strncasecmp(s, UNI_MON[i], 3)) {
            *len = L;
            return i + 1;
        }
        if ((size_t)L == full && !uni_strncasecmp(s, UNI_MON[i], L)) {
            *len = L;
            return i + 1;
        }
        if (L == 4 && i == 8 && !uni_strncasecmp(s, "sept", 4)) {
            *len = L;
            return 9;
        }
    }
    return 0;
}
static int uni_digits(const char *s, int maxd, int *v) {
    int n = 0, x = 0;
    while (isdigit((unsigned char)s[n]) && n < maxd) {
        x = x * 10 + (s[n] - '0');
        n++;
    }
    *v = x;
    return n;
}
int uni_date_ok(int y, int m, int d, char *iso) {
    char t[16];
    snprintf(t, sizeof t, "%04d-%02d-%02d", y, m, d);
    if (!valid_date(t)) return 0;
    if (iso) memcpy(iso, t, 11);
    return 1;
}
static int uni_date_tail_ok(const char *p) {
    return !isalnum((unsigned char)*p) && *p != ':' && *p != '/' && *p != '%';
}
/* Parse a date at s (which must be a token start). Returns bytes consumed or 0.
   dmy: 1 = day first for numeric dates, 0 = month first. */
int uni_scan_date(const char *s, int dmy, char *iso) {
    int a, b, c, n1, n2, n3;
    const char *p;
    if (isdigit((unsigned char)*s)) {
        n1 = uni_digits(s, 4, &a);
        if (n1 == 4 && (s[4] == '-' || s[4] == '/' || s[4] == '.')) {
            char sep = s[4];
            p = s + 5;
            n2 = uni_digits(p, 2, &b);
            if (n2 && p[n2] == sep) {
                p += n2 + 1;
                n3 = uni_digits(p, 2, &c);
                if (n3 && !isdigit((unsigned char)p[n3]) && uni_date_tail_ok(p + n3) && uni_date_ok(a, b, c, iso))
                    return (int)(p + n3 - s);
            }
            return 0;
        }
        if (n1 >= 1 && n1 <= 2 && (s[n1] == '-' || s[n1] == '/' || s[n1] == '.')) {
            char sep = s[n1];
            p = s + n1 + 1;
            n2 = uni_digits(p, 2, &b);
            if (n2 && p[n2] == sep) {
                p += n2 + 1;
                n3 = uni_digits(p, 4, &c);
                if ((n3 == 4 || (n3 == 2 && sep != '.')) && uni_date_tail_ok(p + n3)) {
                    int y = n3 == 2 ? 2000 + c : c;
                    if (dmy ? uni_date_ok(y, b, a, iso) : uni_date_ok(y, a, b, iso)) return (int)(p + n3 - s);
                }
                return 0;
            }
        }
        /* D Mon YYYY, D-Mon-YY, D/Mon/YYYY */
        if (n1 >= 1 && n1 <= 2) {
            p = s + n1;
            const char *q = p;
            while (*q == ' ' || *q == '-' || *q == '/') q++;
            if (q > p) {
                int ml = 0, mon = uni_month_at(q, &ml);
                if (mon) {
                    q += ml;
                    if (*q == '.') q++;
                    while (*q == ' ' || *q == '-' || *q == ',' || *q == '/') q++;
                    n3 = uni_digits(q, 4, &c);
                    if ((n3 == 4 || n3 == 2) && !isdigit((unsigned char)q[n3]) && uni_date_tail_ok(q + n3)) {
                        int y = n3 == 2 ? 2000 + c : c;
                        if (uni_date_ok(y, mon, a, iso)) return (int)(q + n3 - s);
                    }
                }
            }
        }
        return 0;
    }
    if (isalpha((unsigned char)*s)) { /* Mon D, YYYY */
        int ml = 0, mon = uni_month_at(s, &ml);
        if (!mon) return 0;
        p = s + ml;
        if (*p == '.') p++;
        if (*p != ' ' && *p != '-') return 0;
        while (*p == ' ' || *p == '-') p++;
        n1 = uni_digits(p, 2, &a);
        if (!n1 || isdigit((unsigned char)p[n1])) return 0;
        p += n1;
        if (*p == 't' || *p == 's' || *p == 'n' || *p == 'r') { /* 1st 2nd 3rd 4th */
            if (isalpha((unsigned char)p[1]) && !isalpha((unsigned char)p[2])) p += 2;
        }
        while (*p == ',' || *p == ' ' || *p == '-') p++;
        n3 = uni_digits(p, 4, &c);
        if ((n3 == 4 || n3 == 2) && !isdigit((unsigned char)p[n3]) && uni_date_tail_ok(p + n3)) {
            int y = n3 == 2 ? 2000 + c : c;
            if (uni_date_ok(y, mon, a, iso)) return (int)(p + n3 - s);
        }
    }
    return 0;
}

/* Decide day-first or month-first from every numeric a/b/yyyy date in the text.
 *ambiguous is set when such dates exist but none of them settles the question; the fallback is used then. */
static int uni_detect_dmy(const char *text, int fallback, int *ambiguous) {
    int dmy_ev = 0, mdy_ev = 0, unsure = 0;
    for (const char *p = text; *p; p++) {
        if (!isdigit((unsigned char)*p) || (p > text && (isalnum((unsigned char)p[-1]) || p[-1] == '/' || p[-1] == '-' || p[-1] == '.'))) continue;
        int a, b, c, n1, n2, n3;
        n1 = uni_digits(p, 2, &a);
        if (n1 < 1 || (p[n1] != '/' && p[n1] != '-' && p[n1] != '.')) continue;
        char sep = p[n1];
        const char *q = p + n1 + 1;
        n2 = uni_digits(q, 2, &b);
        if (!n2 || q[n2] != sep) continue;
        q += n2 + 1;
        n3 = uni_digits(q, 4, &c);
        if (n3 != 4 && n3 != 2) continue;
        if (a > 12 && a <= 31) dmy_ev++;
        if (b > 12 && b <= 31) mdy_ev++;
        if (a >= 1 && a <= 12 && b >= 1 && b <= 12 && a != b) unsure++;
        p = q + n3 - 1;
    }
    *ambiguous = 0;
    if (mdy_ev && !dmy_ev) return 0;
    if (dmy_ev) return 1;
    *ambiguous = unsure > 0;
    return fallback;
}

/* ------------------------------------------------------- European number styles */
static int uni_dig(char c) { return isdigit((unsigned char)c) != 0; }
/* Length of a decimal-comma amount at p ("1.234,56", "12,50") or 0. */
static int uni_comma_amount(const char *p) {
    int n = 0, lead = 0;
    while (uni_dig(p[n])) n++;
    lead = n;
    if (!n || n > 13) return 0;
    if (p[n] == '.') {
        if (lead > 3) return 0;
        while (p[n] == '.' && uni_dig(p[n + 1]) && uni_dig(p[n + 2]) && uni_dig(p[n + 3]) && !uni_dig(p[n + 4])) n += 4;
    }
    if (p[n] != ',' || !uni_dig(p[n + 1]) || !uni_dig(p[n + 2]) || uni_dig(p[n + 3])) return 0;
    if (p[n + 3] == ',' || (p[n + 3] == '.' && uni_dig(p[n + 4]))) return 0;
    return n + 3;
}
/* Length of a decimal-point amount at p ("1,234.56") or 0. */
static int uni_point_amount(const char *p) {
    int n = 0;
    while (uni_dig(p[n]) || (n && p[n] == ',' && uni_dig(p[n + 1]))) n++;
    if (!n || p[n] != '.' || !uni_dig(p[n + 1]) || !uni_dig(p[n + 2]) || uni_dig(p[n + 3]) || p[n + 3] == '.') return 0;
    return n + 3;
}
/* Rewrites the text in place so the rest of the parser only sees decimal points. Same width, so columns stay aligned:
   "1.234,56" -> "1,234.56" and "05.11.26" -> "05/11/26" when the document uses decimal commas; "1'234.56" -> "1,234.56" always. */
void uni_localize_numbers(char *text) {
    char *w = text;
    for (char *r = text; *r; r++) { /* thousands groups separated by a no-break space or an apostrophe */
        unsigned char c = (unsigned char)*r;
        int len = c == '\'' ? 1 : (c == 0xc2 && (unsigned char)r[1] == 0xa0)                                                               ? 2
                              : (c == 0xe2 && (unsigned char)r[1] == 0x80 && ((unsigned char)r[2] == 0xaf || (unsigned char)r[2] == 0x99)) ? 3
                                                                                                                                           : 0;
        if (len && r > text && uni_dig(w[-1]) && uni_dig(r[len]) && uni_dig(r[len + 1]) && uni_dig(r[len + 2]) && !uni_dig(r[len + 3])) {
            const char *e = r + len + 3; /* find which decimal mark ends this number */
            while (*e == '\'' || (unsigned char)*e >= 0x80 || uni_dig(*e)) e++;
            if (*e == ',' || *e == '.') {
                *w++ = *e == ',' ? '.' : ',';
                r += len - 1;
                continue;
            }
        }
        *w++ = *r;
    }
    *w = 0;
    if (uni_whole) /* "1.200.000" is a whole number with dots between the thousands */
        for (char *p = text; *p; p++) {
            if (!uni_dig(*p) || (p > text && (isalnum((unsigned char)p[-1]) || p[-1] == '.' || p[-1] == ','))) continue;
            int n = 0, lead;
            while (uni_dig(p[n])) n++;
            lead = n;
            while (lead <= 3 && p[n] == '.' && uni_dig(p[n + 1]) && uni_dig(p[n + 2]) && uni_dig(p[n + 3]) && !uni_dig(p[n + 4])) n += 4;
            if (n > lead && !((p[n] == ',' || p[n] == '.') && uni_dig(p[n + 1])))
                for (int i = lead; i < n; i += 4) p[i] = ',';
            p += n - 1;
        }
    int comma = 0, point = 0;
    for (const char *p = text; *p; p++) {
        if (!uni_dig(*p) || (p > text && (isalnum((unsigned char)p[-1]) || p[-1] == '.' || p[-1] == ','))) continue;
        int n = uni_comma_amount(p);
        if (n) comma++;
        else {
            n = uni_point_amount(p);
            point += n > 0;
        }
        if (n) p += n - 1;
    }
    if (!comma || comma <= point) return;
    for (char *p = text; *p; p++) {
        if (!uni_dig(*p) || (p > text && (isalnum((unsigned char)p[-1]) || p[-1] == '.' || p[-1] == ','))) continue;
        int n = uni_comma_amount(p);
        if (n) {
            for (int i = 0; i < n; i++) p[i] = p[i] == '.' ? ',' : p[i] == ',' ? '.'
                                                                               : p[i];
            p += n - 1;
            continue;
        }
        if (uni_dig(p[1]) && p[2] == '.' && uni_dig(p[3]) && uni_dig(p[4]) && p[5] == '.' && uni_dig(p[6]) && uni_dig(p[7]) && !uni_dig(p[8])) {
            p[2] = p[5] = '/';
            p += 7;
        }
    }
}

/* ------------------------------------------------------------------- amounts */
typedef struct {
    long long paise;
    int start, end, neg, plus, cr, dr, zero, col;
} UTok;

/* Parse a monetary token at s. Requires two decimals unless a currency marker is present. */
static int uni_scan_amt(const char *s, UTok *t) {
    const char *p = s;
    int neg = 0, plus = 0, paren = 0, cur = 0;
    memset(t, 0, sizeof *t);
    if (*p == '(') {
        paren = 1;
        p++;
    }
    if (*p == '-') {
        neg = 1;
        p++;
    } else if (*p == '+') {
        plus = 1;
        p++;
    }
    while (*p == ' ' && (p[1] == '$' || p[1] == '-')) p++;
    if (*p == '$') {
        cur = 1;
        p++;
    } else if (uni_ci_starts(p, "rs.")) {
        cur = 1;
        p += 3;
    } else if (uni_ci_starts(p, "rs") && (p[2] == ' ' || isdigit((unsigned char)p[2]))) {
        cur = 1;
        p += 2;
    } else if (uni_ci_starts(p, "inr") && (p[3] == ' ' || isdigit((unsigned char)p[3]))) {
        cur = 1;
        p += 3;
    } else if ((uni_ci_starts(p, "usd") || uni_ci_starts(p, "eur") || uni_ci_starts(p, "gbp")) && (p[3] == ' ' || isdigit((unsigned char)p[3]))) {
        cur = 1;
        p += 3;
    }
    while (*p == ' ' && cur) p++;
    if (*p == '-' && cur && !neg) {
        neg = 1;
        p++;
    } else if (*p == '+' && cur && !plus) {
        plus = 1;
        p++;
    }
    if (!isdigit((unsigned char)*p)) return 0;
    char buf[48];
    int n = 0, digits = 0, grouped = 0;
    while ((isdigit((unsigned char)*p) || *p == ',') && n < 30) {
        if (*p == ',' && (!digits || p[1] == ',' || !isdigit((unsigned char)p[1]))) {
            if (p[1] == '.' || !isdigit((unsigned char)p[1])) break;
        }
        if (*p != ',') {
            buf[n++] = *p;
            digits++;
        } else grouped = isdigit((unsigned char)p[2]) && isdigit((unsigned char)p[3]);
        p++;
    }
    int has_dec = 0;
    if (*p == '.' && isdigit((unsigned char)p[1]) && isdigit((unsigned char)p[2]) && !isdigit((unsigned char)p[3])) {
        buf[n++] = '.';
        buf[n++] = p[1];
        buf[n++] = p[2];
        p += 3;
        has_dec = 1;
    } else if (*p == '.' && isdigit((unsigned char)p[1])) return 0; /* 1.5, 1.234, dotted dates */
    buf[n] = 0;
    if (!has_dec && !cur && !(uni_whole && grouped)) return 0;
    if (digits > 13) return 0;
    if (*p == '.' || *p == '/' || *p == '%' || *p == ':') return 0;
    /* suffixes: Cr / Dr / trailing minus / closing parenthesis */
    int cr = 0, dr = 0;
    if (*p == '$' || (*p == ' ' && p[1] == '$' && !isdigit((unsigned char)p[2]) && p[2] != ' ')) p += *p == '$' ? 1 : 2; /* symbol after the amount */
    else if (*p == ' ' && p[1] == '$' && (p[2] == 0 || (p[2] == ' ' && !isdigit((unsigned char)p[3])))) p += 2;
    const char *q = p;
    while (*q == ' ') q++;
    if ((uni_ci_starts(q, "cr") || uni_ci_starts(q, "dr")) && !isalnum((unsigned char)q[2])) {
        if (tolower((unsigned char)q[0]) == 'c') cr = 1;
        else dr = 1;
        p = q + 2;
    } else if (*p == '-' && (p[1] == 0 || p[1] == ' ')) {
        neg = 1;
        p++;
    } else if (*p == ')' && paren) {
        p++;
        neg = 1;
    } else if (isalpha((unsigned char)*p)) return 0;
    if (paren && !neg) neg = 1;
    /* a time such as 10.18 AM is not money */
    {
        const char *r = p;
        while (*r == ' ') r++;
        if (has_dec && (uni_ci_starts(r, "am") || uni_ci_starts(r, "pm")) && !isalnum((unsigned char)r[2])) return 0;
    }
    int ok = 0;
    long long v = money_minor(buf, &ok);
    if (!ok) return 0;
    t->paise = v;
    t->neg = neg;
    t->plus = plus;
    t->cr = cr;
    t->dr = dr;
    t->zero = (v == 0);
    return (int)(p - s);
}

/* ------------------------------------------------------------------- columns */
enum { UC_DATE = 1,
       UC_DESC,
       UC_DEBIT,
       UC_CREDIT,
       UC_BAL,
       UC_AMT };
typedef struct {
    int type, start, end;
} UColDef;
typedef struct {
    int n, valid;
    UColDef c[10];
} UCols;

static int uni_header_word(const char *line, const char *p, int *type, int *len) {
    static const struct {
        const char *w;
        int t;
    } W[] = {
        /* US, UK and European column titles */
        {"money out", UC_DEBIT},
        {"paid out", UC_DEBIT},
        {"payments out", UC_DEBIT},
        {"subtractions", UC_DEBIT},
        {"money in", UC_CREDIT},
        {"paid in", UC_CREDIT},
        {"payments in", UC_CREDIT},
        {"additions", UC_CREDIT},
        {"soll", UC_DEBIT},
        {"haben", UC_CREDIT},
        {"lastschrift", UC_DEBIT},
        {"gutschrift", UC_CREDIT},
        {"betrag", UC_AMT},
        {"umsatz", UC_AMT},
        {"saldo", UC_BAL},
        {"kontostand", UC_BAL},
        {"datum", UC_DATE},
        {"buchungstag", UC_DATE},
        {"buchung", UC_DATE},
        {"verwendungszweck", UC_DESC},
        {"d\xc3\xa9"
         "bit",
         UC_DEBIT},
        {"cr\xc3\xa9"
         "dit",
         UC_CREDIT},
        {"montant", UC_AMT},
        {"solde", UC_BAL},
        {"libell\xc3\xa9", UC_DESC},
        {"cargo", UC_DEBIT},
        {"abono", UC_CREDIT},
        {"importe", UC_AMT},
        {"fecha", UC_DATE},
        {"concepto", UC_DESC},
        {"withdrawals", UC_DEBIT},
        {"withdrawal", UC_DEBIT},
        {"withdrawn", UC_DEBIT},
        {"debits", UC_DEBIT},
        {"debit", UC_DEBIT},
        {"dr", UC_DEBIT},
        {"deposits", UC_CREDIT},
        {"deposit", UC_CREDIT},
        {"credits", UC_CREDIT},
        {"credit", UC_CREDIT},
        {"cr", UC_CREDIT},
        {"balance", UC_BAL},
        {"amount", UC_AMT},
        {"amt", UC_AMT},
        {"date", UC_DATE},
        {"narration", UC_DESC},
        {"description", UC_DESC},
        {"particulars", UC_DESC},
        {"details", UC_DESC},
        {"remarks", UC_DESC}};
    for (size_t i = 0; i < sizeof W / sizeof W[0]; i++)
        if (uni_word_at(line, p, W[i].w)) {
            *type = W[i].t;
            *len = (int)strlen(W[i].w);
            return 1;
        }
    return 0;
}
/* A header row has a date word and at least one money-column word. */
static int uni_parse_header(const char *line, UCols *cols) {
    UCols t;
    memset(&t, 0, sizeof t);
    int has_date = 0, money = 0;
    for (const char *p = line; *p && t.n < 10; p++) {
        if (p > line && isalnum((unsigned char)p[-1])) continue;
        int type, len;
        if (!uni_header_word(line, p, &type, &len)) continue;
        if (type == UC_DATE) has_date = 1;
        if (type == UC_DEBIT || type == UC_CREDIT || type == UC_BAL || type == UC_AMT) money++;
        if (type == UC_DESC || type == UC_DATE) {
            p += len - 1;
            continue;
        }
        /* "Withdrawal Amt." should be one column ending after Amt */
        int end = (int)(p - line) + len;
        const char *q = p + len;
        while (*q == ' ') q++;
        if ((type == UC_DEBIT || type == UC_CREDIT) && (uni_word_at(line, q, "amt") || uni_word_at(line, q, "amount"))) {
            q += uni_word_at(line, q, "amt") ? 3 : 6;
            if (*q == '.') q++;
            end = (int)(q - line);
            p = q - 1;
        } else p += len - 1;
        t.c[t.n].type = type;
        t.c[t.n].start = (int)(p + 1 - line) - len;
        if (t.c[t.n].start < 0) t.c[t.n].start = 0;
        t.c[t.n].end = end;
        t.n++;
    }
    if (!has_date || !money) return 0;
    t.valid = 1;
    *cols = t;
    return 1;
}
static int uni_assign_col(const UCols *cols, int start, int end) {
    if (!cols->valid) return 0;
    int best = 0, bestd = 9999, mid = (start + end) / 2;
    for (int i = 0; i < cols->n; i++) {
        int cs = cols->c[i].start, ce = cols->c[i].end, cm = (cs + ce) / 2;
        int d = abs(end - ce);
        if (abs(start - cs) < d) d = abs(start - cs);
        if (abs(mid - cm) < d) d = abs(mid - cm);
        if (d < bestd) {
            bestd = d;
            best = cols->c[i].type;
        }
    }
    return bestd <= 14 ? best : 0;
}

/* A bare whole number such as "850" counts as money only when it ends under a money column. */
static int uni_scan_whole(const char *p, int start, const UCols *cols, UTok *t) {
    int neg = *p == '-', n = neg;
    if (!uni_whole || !cols->valid) return 0;
    while (isdigit((unsigned char)p[n]) && n < 13) n++;
    if (n == neg || (p[n] && p[n] != ' ')) return 0;
    for (int i = 0; i < cols->n; i++) {
        if (cols->c[i].type < UC_DEBIT || abs(start + n - cols->c[i].end) > 3) continue;
        memset(t, 0, sizeof *t);
        t->paise = atoll(p + neg) * 100;
        t->neg = neg;
        t->zero = t->paise == 0;
        return n;
    }
    return 0;
}
/* ------------------------------------------------------------ row detection */
/* A row starts with [serial] date. Returns the offset just after the date(s). */
/* Statement period used to complete dates printed without a year; ymd = 0 means "do not accept such dates". */
static TLS int uni_period_end = 0;
/* "11/05" or "05 Nov" followed by a space: completed with the year that puts it in the 12 months up to the period end. */
static int uni_scan_short_date(const char *s, int dmy, char *iso) {
    if (!uni_period_end) return 0;
    int a, b, d = 0, m = 0, n1 = uni_digits(s, 2, &a), used = 0;
    if (n1 && s[n1] == '/') {
        int n2 = uni_digits(s + n1 + 1, 2, &b);
        if (!n2) return 0;
        used = n1 + 1 + n2;
        d = dmy ? a : b;
        m = dmy ? b : a;
    } else if (n1 && (s[n1] == ' ' || s[n1] == '-')) {
        int ml = 0;
        m = uni_month_at(s + n1 + 1, &ml);
        if (!m) return 0;
        d = a;
        used = n1 + 1 + ml;
    } else if (isalpha((unsigned char)*s)) {
        int ml = 0;
        m = uni_month_at(s, &ml);
        if (!m || s[ml] != ' ') return 0;
        int n2 = uni_digits(s + ml + 1, 2, &d);
        if (!n2) return 0;
        used = ml + 1 + n2;
    } else return 0;
    if (s[used] != ' ') return 0;
    int y = uni_period_end / 10000;
    if (m * 100 + d > uni_period_end % 10000) y--;
    return uni_date_ok(y, m, d, iso) ? used : 0;
}
static int uni_scan_row_date(const char *s, int dmy, char *iso) {
    int n = uni_scan_date(s, dmy, iso);
    return n ? n : uni_scan_short_date(s, dmy, iso);
}
static int uni_row_start(const char *line, int dmy, char *iso) {
    const char *p = line;
    while (*p == ' ' || *p == '|') p++;
    if (!*p) return 0;
    const char *q = p;
    int serial = 0;
    while (isdigit((unsigned char)*q) && serial < 6) {
        q++;
        serial++;
    }
    if (serial && serial <= 5 && (*q == ' ' || *q == '.') && q > p) {
        const char *r = q + 1;
        while (*r == ' ') r++;
        char tmp[11];
        if (uni_scan_row_date(r, dmy, tmp)) p = r; /* skip the serial number */
    }
    int n = uni_scan_row_date(p, dmy, iso);
    if (!n) return 0;
    const char *e = p + n;
    /* optional value date directly after the transaction date */
    const char *v = e;
    while (*v == ' ') v++;
    char tmp[11];
    if (v > e) {
        int n2 = uni_scan_row_date(v, dmy, tmp);
        if (n2) e = v + n2;
    }
    return (int)(e - line);
}

static int uni_is_noise(const char *line) {
    const char *p = line;
    while (*p == ' ' || *p == '|') p++;
    if (!*p) return 1;
    static const char *PFX[] = {"page ", "opening balance", "closing balance", "brought forward", "carried forward", "b/f", "c/f",
                                "total ", "statement", "generated", "this is a", "computer generated", "registered office", "customer", "account no", "a/c ",
                                "ifsc", "branch", "sl no", "sr no", "s.no", "end of statement", "disclaimer", "www.", "http", "date ", "txn date", "tran date",
                                "value date", "transaction date", "unless the constituent", "legends", "closing bal", "opening bal", "important", "note:", "notes:",
                                "for any", "customer care", "contact us", "beginning balance", "ending balance", "previous balance", "new balance", "start balance", "end balance", NULL};
    for (int i = 0; PFX[i]; i++)
        if (uni_ci_starts(p, PFX[i])) return 1;
    if (*p == '*' || *p == '=' || (*p == '-' && p[1] == '-') || *p == '_') return 1;
    if (uni_ci_find(p, "page ") && uni_ci_find(p, " of ")) return 1;
    return 0;
}

/* ---------------------------------------------------------------- references */
static int uni_extract_ref(const char *line, char *out, size_t cap, const char **keypos) {
    static const char *KEYS[] = {"upi transaction id", "transaction id", "txn id", "txn no", "utr no", "utr number", "utr", "rrn",
                                 "reference no", "reference number", "ref no", "ref. no", "ref number", "ref no.", "chq no", "cheque no", "chq/ref no", "order id", NULL};
    const char *best = NULL;
    int bl = 0;
    for (int i = 0; KEYS[i]; i++) {
        const char *k = uni_ci_find(line, KEYS[i]);
        if (k && (!best || k < best)) {
            best = k;
            bl = (int)strlen(KEYS[i]);
        }
    }
    out[0] = 0;
    if (best) {
        if (keypos) *keypos = best;
        const char *v = best + bl;
        while (*v == ' ' || *v == ':' || *v == '#' || *v == '.' || *v == '-') v++;
        size_t n = 0;
        while (*v && !isspace((unsigned char)*v) && n + 1 < cap) {
            if (isalnum((unsigned char)*v)) out[n++] = (char)toupper((unsigned char)*v);
            v++;
        }
        out[n] = 0;
        return n >= 5;
    }
    /* UPI RRN: exactly 12 digits bounded by non-digits */
    for (const char *p = line; *p; p++) {
        if (!isdigit((unsigned char)*p) || (p > line && isdigit((unsigned char)p[-1]))) continue;
        int n = 0;
        while (isdigit((unsigned char)p[n])) n++;
        if (n == 12) {
            memcpy(out, p, 12);
            out[12] = 0;
            return 1;
        }
        p += n - 1;
    }
    return 0;
}

/* -------------------------------------------------------------------- blocks */
typedef struct {
    int active, page, nlines, nt, hint, hint_strength, amounts_seen;
    char date[11], text[1024], ref[96];
    UTok t[UNI_MAX_TOK];
    uint64_t span;
} UBlock;

static void uni_text_add(UBlock *b, const char *w, size_t n) {
    size_t cur = strlen(b->text);
    if (cur + n + 2 >= sizeof b->text) return;
    if (cur) b->text[cur++] = ' ';
    memcpy(b->text + cur, w, n);
    b->text[cur + n] = 0;
}
static void uni_hint(UBlock *b, int dir, int strength) {
    if (strength > b->hint_strength) {
        b->hint = dir;
        b->hint_strength = strength;
    }
}
/* Consume one line of the block starting at byte offset `from`. */
static void uni_block_line(UBlock *b, const char *line, int from, const UCols *cols) {
    const char *keypos = NULL;
    char ref[96];
    const char *end = line + strlen(line);
    if (uni_extract_ref(line + from, ref, sizeof ref, &keypos) && !b->ref[0]) {
        snprintf(b->ref, sizeof b->ref, "%s", ref);
    }
    if (keypos) end = keypos; /* text after the reference keyword is not description */
    b->span = uni_fnv(b->span, line);
    b->nlines++;
    const char *p = line + from;
    while (p < end) {
        while (p < end && *p == ' ') p++;
        if (p >= end) break;
        UTok t;
        int n = ((p == line || p[-1] == ' ' || p[-1] == '(') ? uni_scan_amt(p, &t) : 0);
        if (n <= 0 && (p == line || p[-1] == ' ')) n = uni_scan_whole(p, (int)(p - line), cols, &t);
        if (n > 0 && p + n <= end + 0) {
            t.start = (int)(p - line);
            t.end = (int)(p + n - line);
            t.col = uni_assign_col(cols, t.start, t.end);
            if (b->nt < UNI_MAX_TOK) b->t[b->nt++] = t;
            b->amounts_seen++;
            p += n;
            continue;
        }
        const char *w = p;
        while (w < end && *w != ' ') w++;
        size_t wl = (size_t)(w - p);
        char word[64];
        size_t cl = wl < sizeof word - 1 ? wl : sizeof word - 1;
        memcpy(word, p, cl);
        word[cl] = 0;
        int standalone = 0;
        {
            const char *la = w;
            while (la < end && *la == ' ') la++;
            UTok lt;
            standalone = (la >= end) || uni_scan_amt(la, &lt) > 0;
        }
        if (standalone && (!uni_strcasecmp(word, "debit") || !uni_strcasecmp(word, "dr") || !uni_strcasecmp(word, "withdrawal") || !uni_strcasecmp(word, "debited"))) uni_hint(b, 1, 2);
        else if (standalone && (!uni_strcasecmp(word, "credit") || !uni_strcasecmp(word, "cr") || !uni_strcasecmp(word, "deposit") || !uni_strcasecmp(word, "credited"))) uni_hint(b, 2, 2);
        else if (!(wl == 1 && (word[0] == '-' || word[0] == '|'))) {
            /* drop clock times (10:18 / AM / PM) from descriptions */
            int is_time = (isdigit((unsigned char)word[0]) && strchr(word, ':')) || !uni_strcasecmp(word, "am") || !uni_strcasecmp(word, "pm");
            if (!is_time) uni_text_add(b, p, wl); /* copy from the line itself: `word` is truncated to 63 bytes */
        }
        p = w;
    }
}

static int uni_finite_text(const char *t, const char *needle) { return uni_ci_find(t, needle) != NULL; }

/* Convert a completed block into a row (direction is settled later, after chain analysis). */
static void uni_block_finish(UBlock *b, URow *r, const UCols *cols_at_start) {
    (void)cols_at_start;
    memset(r, 0, sizeof *r);
    memcpy(r->date, b->date, sizeof r->date);
    snprintf(r->desc, sizeof r->desc, "%.500s", b->text);
    snprintf(r->ref, sizeof r->ref, "%s", b->ref);
    r->page = b->page;
    snprintf(r->span, sizeof r->span, "%016llx", (unsigned long long)b->span);
    snprintf(r->confidence, sizeof r->confidence, "high");
    /* start-of-description direction tags and UPI /DR/ /CR/ markers */
    const char *d = b->text;
    int hint = b->hint, hs = b->hint_strength;
    if (uni_ci_starts(d, "paid to ") || uni_ci_starts(d, "sent to ") || uni_ci_starts(d, "to ") || uni_ci_starts(d, "transfer to ")) {
        if (hs < 1) {
            hint = 1;
            hs = 1;
        }
    }
    if (uni_ci_starts(d, "received from ") || uni_ci_starts(d, "from ") || uni_ci_starts(d, "by ") || uni_ci_starts(d, "transfer from ")) {
        if (hs < 1) {
            hint = 2;
            hs = 1;
        }
    }
    if (hs < 1) {
        int hf = uni_find_word(d, "from") != NULL, ht = uni_find_word(d, "to") != NULL;
        if (hf != ht) {
            hint = hf ? 2 : 1;
            hs = 1;
        }
    }
    if (uni_finite_text(d, "/dr/") || uni_finite_text(d, "-dr-")) {
        if (hs < 2) {
            hint = 1;
            hs = 2;
        }
    }
    if (uni_finite_text(d, "/cr/") || uni_finite_text(d, "-cr-")) {
        if (hs < 2) {
            hint = 2;
            hs = 2;
        }
    }

    /* amounts */
    int bal_i = -1, amt_i = -1, deb_i = -1, cred_i = -1, nz = 0, col_used = 0;
    for (int i = 0; i < b->nt; i++) {
        switch (b->t[i].col) {
        case UC_BAL:
            bal_i = i;
            col_used = 1;
            break;
        case UC_DEBIT:
            if (!b->t[i].zero) {
                if (deb_i >= 0) r->ambiguous = 1;
                deb_i = i;
            }
            col_used = 1;
            break;
        case UC_CREDIT:
            if (!b->t[i].zero) {
                if (cred_i >= 0) r->ambiguous = 1;
                cred_i = i;
            }
            col_used = 1;
            break;
        case UC_AMT:
            if (amt_i >= 0) r->ambiguous = 1;
            amt_i = i;
            col_used = 1;
            break;
        default: break;
        }
    }
    int src = 0; /* 3 = column or signed, 2 = positional */
    if (col_used && (deb_i >= 0 || cred_i >= 0 || amt_i >= 0)) {
        if (deb_i >= 0 && cred_i >= 0) {
            r->ambiguous = 1;
            amt_i = deb_i;
            hint = 0;
            hs = 0;
        } else if (deb_i >= 0) {
            amt_i = deb_i;
            hint = 1;
            hs = 3;
        } else if (cred_i >= 0) {
            amt_i = cred_i;
            hint = 2;
            hs = 3;
        }
        if (amt_i >= 0 && bal_i < 0) { /* unassigned trailing token may still be the balance */
            for (int i = b->nt - 1; i > amt_i; i--)
                if (b->t[i].col == 0) {
                    bal_i = i;
                    break;
                }
        }
        src = 3;
    } else if (b->nt > 0) {
        /* No usable column layout: positional heuristic, to be verified by the balance chain. */
        int idx[UNI_MAX_TOK], k = 0;
        for (int i = 0; i < b->nt; i++) {
            if (!b->t[i].zero) idx[k++] = i;
            nz++;
        }
        if (k == 0) {
            amt_i = 0;
        } else if (k == 1) amt_i = idx[0];
        else if (k == 2) {
            amt_i = idx[0];
            bal_i = idx[1];
            r->ambiguous = 2;
        } /* amount + balance (verified later) */
        else if (k == 3) {
            bal_i = idx[2];
            /* [debit, credit, balance] with a zero placeholder was removed above, so two real values here is ambiguous */
            amt_i = idx[0];
            r->ambiguous = 1;
        } else {
            amt_i = idx[0];
            r->ambiguous = 1;
        }
        if (b->nt == 3 && (b->t[0].zero || b->t[1].zero) && !(b->t[0].zero && b->t[1].zero)) {
            /* [0.00, X, bal] or [X, 0.00, bal]: position tells debit/credit */
            int xi = b->t[0].zero ? 1 : 0;
            amt_i = xi;
            bal_i = 2;
            r->ambiguous = 0;
            if (hs < 2) {
                hint = xi == 0 ? 1 : 2;
                hs = 2;
            }
        }
        src = 2;
    }
    if (amt_i >= 0 && b->t[amt_i].col == UC_AMT && !b->t[amt_i].cr && !b->t[amt_i].dr && !b->t[amt_i].plus) r->amt_sign = b->t[amt_i].neg ? 1 : 2;
    if (amt_i >= 0) {
        UTok *a = &b->t[amt_i];
        r->paise = a->paise < 0 ? -a->paise : a->paise;
        if (a->plus) {
            if (hs < 3) {
                hint = 2;
                hs = 3;
            }
        }
        if (a->neg && !col_used) {
            if (hs < 3) {
                hint = 1;
                hs = 3;
            }
        }
        if (a->cr) {
            if (hs < 3) {
                hint = 2;
                hs = 3;
            }
        }
        if (a->dr) {
            if (hs < 3) {
                hint = 1;
                hs = 3;
            }
        }
        if (a->neg && col_used && a->col == UC_AMT) {
            hint = 1;
            hs = 3;
        }
    }
    if (bal_i >= 0) {
        long long v = b->t[bal_i].paise;
        if (b->t[bal_i].neg || b->t[bal_i].dr) v = -llabs(v);
        r->balance = v;
        r->balance_valid = 1;
        if (b->t[bal_i].zero) r->balance = 0;
    }
    (void)src;
    snprintf(r->direction, sizeof r->direction, "%s", hint == 1 ? "outgoing" : hint == 2 ? "incoming"
                                                                                         : "");
    r->chain_ok = 0;
    /* stash hint strength in `ai_cat` temporarily? no: encode in reason for later stages */
    r->chain_conflict = hs; /* temporarily = hint strength, rewritten by uni_settle */
    r->valid = valid_date(r->date) && r->paise > 0 && r->desc[0];
    if (!r->desc[0] && r->ref[0]) snprintf(r->desc, sizeof r->desc, "Transaction %s", r->ref);
    r->valid = valid_date(r->date) && r->paise > 0 && r->desc[0];
    snprintf(r->kind, sizeof r->kind, "unknown");
    snprintf(r->category, sizeof r->category, "Other");
}

/* ---------------------------------------------------------- header summaries */
typedef struct {
    const char *label;
    int kind;
} USumLabel;
static void uni_summary(char **lines, int nlines, const int *is_row, UReport *rep) {
    static const USumLabel L[] = {
        {"opening balance", 1}, {"beginning balance", 1}, {"start balance", 1}, {"previous balance", 1}, {"ending balance", 2}, {"end balance", 2}, {"new balance", 2}, {"opening bal", 1}, {"brought forward", 1}, {"closing balance", 2}, {"closing bal", 2}, {"total deposits", 3}, {"total deposit", 3}, {"total credits", 3}, {"total credit", 3}, {"total money in", 3}, {"total withdrawals", 4}, {"total withdrawal", 4}, {"total withdrawn", 4}, {"total debits", 4}, {"total debit", 4}, {"total money out", 4}};
    for (int li = 0; li < nlines; li++) {
        if (is_row[li]) continue;
        const char *line = lines[li];
        struct {
            int kind, pos;
        } found[6];
        int nf = 0;
        for (size_t i = 0; i < sizeof L / sizeof L[0] && nf < 6; i++) {
            const char *p = uni_ci_find(line, L[i].label);
            if (!p) continue;
            int dup = 0;
            for (int j = 0; j < nf; j++)
                if (abs(found[j].pos - (int)(p - line)) < 4) dup = 1;
            if (!dup) {
                found[nf].kind = L[i].kind;
                found[nf].pos = (int)(p - line);
                nf++;
            }
        }
        if (!nf) continue;
        for (int i = 0; i < nf; i++)
            for (int j = i + 1; j < nf; j++)
                if (found[j].pos < found[i].pos) {
                    int k = found[i].kind, q = found[i].pos;
                    found[i] = found[j];
                    found[j].kind = k;
                    found[j].pos = q;
                }
        /* amounts on the same line */
        long long vals[6];
        int vpos[6], nv = 0;
        for (const char *p = line; *p && nv < 6; p++) {
            if (p > line && p[-1] != ' ' && p[-1] != ':' && p[-1] != '(') continue;
            UTok t;
            int n = uni_scan_amt(p, &t);
            if (n) {
                vals[nv] = t.paise < 0 ? -t.paise : t.paise;
                vpos[nv] = (int)(p - line);
                nv++;
                p += n - 1;
            }
        }
        int assigned[6] = {0};
        if (nv > 0) { /* label: value pairs on one line */
            for (int v = 0; v < nv; v++) {
                int label = -1;
                for (int i = 0; i < nf; i++)
                    if (found[i].pos < vpos[v]) label = i;
                if (label >= 0 && !assigned[label]) {
                    assigned[label] = 1;
                    int k = found[label].kind;
                    if (k == 1 && !rep->has_open) {
                        rep->opening = vals[v];
                        rep->has_open = 1;
                    } else if (k == 2 && !rep->has_close) {
                        rep->closing = vals[v];
                        rep->has_close = 1;
                    } else if (k == 3 && !rep->has_hcredit) {
                        rep->hdr_credit = vals[v];
                        rep->has_hcredit = 1;
                    } else if (k == 4 && !rep->has_hdebit) {
                        rep->hdr_debit = vals[v];
                        rep->has_hdebit = 1;
                    }
                }
            }
            if (nv >= nf) continue;
        }
        /* labels on this line, values on a following line, in label order */
        for (int ahead = 1; ahead <= 3 && li + ahead < nlines; ahead++) {
            const char *nl = lines[li + ahead];
            const char *t = nl;
            while (*t == ' ') t++;
            if (!*t) continue;
            long long v2[6];
            int n2 = 0;
            for (const char *p = nl; *p && n2 < 6; p++) {
                if (p > nl && p[-1] != ' ' && p[-1] != '(') continue;
                UTok t2;
                int n = uni_scan_amt(p, &t2);
                if (n) {
                    v2[n2++] = t2.paise < 0 ? -t2.paise : t2.paise;
                    p += n - 1;
                }
            }
            if (n2 == nf) {
                for (int i = 0; i < nf; i++) {
                    int k = found[i].kind;
                    if (k == 1 && !rep->has_open) {
                        rep->opening = v2[i];
                        rep->has_open = 1;
                    } else if (k == 2 && !rep->has_close) {
                        rep->closing = v2[i];
                        rep->has_close = 1;
                    } else if (k == 3 && !rep->has_hcredit) {
                        rep->hdr_credit = v2[i];
                        rep->has_hcredit = 1;
                    } else if (k == 4 && !rep->has_hdebit) {
                        rep->hdr_debit = v2[i];
                        rep->has_hdebit = 1;
                    }
                }
            }
            break;
        }
    }
}

/* ------------------------------------------------- chain, direction, rules */
static void uni_fmt_money(long long p, char *out, size_t cap) {
    long long a = llabs(p);
    snprintf(out, cap, "%s%lld.%02lld", p < 0 ? "-" : "", a / 100, a % 100);
}

static const struct {
    const char *category;
    const char *words[24];
} UNI_CATS[] = {
    {"Food", {"swiggy", "zomato", "blinkit", "zepto", "bigbasket", "magicpin", "restaurant", "cafe", "coffee", "starbucks", "dominos", "domino's", "mcdonald", "burger", "kfc", "pizza", "canteen", "bakery", "dmart", "grocery", "supermarket", "instamart", NULL}},
    {"Travel", {"uber", "ola ", "olacabs", "rapido", "metro", "irctc", "redbus", "makemytrip", "indigo", "air india", "railway", "fastag", "petrol", "fuel", "irctc", NULL}},
    {"Bills", {"electricity", "bescom", "tneb", "recharge", "airtel", "jio ", "vodafone", "broadband", "gas bill", "water bill", "insurance", "premium", "emi", "loan", "bharat bill", "bbps", NULL}},
    {"Shopping", {"amazon", "flipkart", "myntra", "ajio", "meesho", "nykaa", "decathlon", "ikea", "croma", "reliance retail", NULL}},
    {"Education", {"cbse", "university", "college", "school fee", "tuition", "udemy", "coursera", "byju", "unacademy", NULL}},
    {"Entertainment", {"netflix", "spotify", "hotstar", "prime video", "cinema", "bookmyshow", "pvr", "inox", "youtube", "google play", "steam", NULL}},
    {"Health", {"pharmacy", "medical", "hospital", "apollo", "medplus", "1mg", "pharmeasy", "clinic", "diagnostic", NULL}},
};
/* Keyword match with a left word boundary (so "coffee" never matches "fee"); short
   keywords also need a right boundary (so "emirates" never matches "emi"). */
static int uni_kw(const char *s, const char *w) {
    size_t wl = strlen(w);
    for (const char *p = uni_ci_find(s, w); p; p = uni_ci_find(p + 1, w)) {
        if (p > s && isalnum((unsigned char)p[-1]) && isalnum((unsigned char)w[0])) continue;
        if (wl <= 4 && isalnum((unsigned char)p[wl]) && isalnum((unsigned char)w[wl - 1])) continue;
        return 1;
    }
    return 0;
}
static int uni_has_any(const char *s, const char *const *w) {
    for (int i = 0; w[i]; i++)
        if (uni_kw(s, w[i])) return 1;
    return 0;
}

/* Deterministic accounting rules. They only run once direction is trustworthy. */
void uni_apply_rules(URow *r) {
    snprintf(r->kind, sizeof r->kind, "unknown");
    snprintf(r->category, sizeof r->category, "Other");
    r->auto_ok = 0;
    int out = !strcmp(r->direction, "outgoing"), in = !strcmp(r->direction, "incoming");
    if (!out && !in) {
        snprintf(r->reason, sizeof r->reason, "Direction could not be determined");
        return;
    }
    static const char *inc[] = {"salary", "payroll", "stipend", "interest credit", "int.pd", "int pd", "interest paid", "dividend", NULL};
    static const char *ref[] = {"refund", "reversal", "chargeback", "cashback", "reversed", NULL};
    static const char *fee[] = {"charges", "fee", "gst", "penalty", "annual maintenance", "sms alert", "service tax", "processing fee", "late payment", NULL};
    if (in && uni_has_any(r->desc, inc)) {
        snprintf(r->kind, sizeof r->kind, "income");
        snprintf(r->reason, sizeof r->reason, "Keyword rule: income");
        r->auto_ok = 1;
        return;
    }
    if (in && uni_has_any(r->desc, ref)) {
        snprintf(r->kind, sizeof r->kind, "refund");
        snprintf(r->reason, sizeof r->reason, "Keyword rule: refund");
        r->auto_ok = 1;
        return;
    }
    if (out && uni_has_any(r->desc, fee)) {
        snprintf(r->kind, sizeof r->kind, "expense");
        snprintf(r->category, sizeof r->category, "Bills");
        snprintf(r->reason, sizeof r->reason, "Keyword rule: bank or service fee");
        r->auto_ok = 1;
        return;
    }
    if (out)
        for (size_t i = 0; i < sizeof UNI_CATS / sizeof UNI_CATS[0]; i++)
            if (uni_has_any(r->desc, UNI_CATS[i].words)) {
                snprintf(r->kind, sizeof r->kind, "expense");
                snprintf(r->category, sizeof r->category, "%s", UNI_CATS[i].category);
                snprintf(r->reason, sizeof r->reason, "Verified merchant keyword rule");
                r->auto_ok = 1;
                return;
            }
    /* V7.9.2: the statement itself says money left/arrived (balance chain, Dr/Cr tag or column). Record it so the
       Overview totals move: outgoing -> expense, incoming -> income. Low-confidence rows stay in review. */
    if (strcmp(r->confidence, "low") != 0) {
        snprintf(r->kind, sizeof r->kind, "%s", out ? "expense" : "income");
        snprintf(r->reason, sizeof r->reason, "Direction verified from statement (%s): recorded as %s", r->confidence, out ? "expense" : "income");
        r->auto_ok = 1;
        return;
    }
    snprintf(r->reason, sizeof r->reason, in ? "Incoming funds: income, refund or transfer unclear" : "Outgoing payment: expense or transfer unclear");
}

/* Verify the running balance, decide direction and eligibility for each row. */
static void uni_settle(URow *r, int n, UReport *rep) {
    int idx[UNI_MAX_ROWS], m = 0;
    (void)idx;
    (void)m;
    int fwd = 0, rev = 0, pairs = 0;
    for (int i = 0; i + 1 < n; i++) {
        if (!r[i].valid || !r[i + 1].valid || !r[i].balance_valid || !r[i + 1].balance_valid) continue;
        pairs++;
        long long d = r[i + 1].balance - r[i].balance; /* row i older (forward) */
        if (llabs(d) == r[i + 1].paise) fwd++;
        long long e = r[i].balance - r[i + 1].balance; /* row i+1 older (newest first) */
        if (llabs(e) == r[i].paise) rev++;
    }
    rep->chain_pairs = pairs;
    rep->reverse_order = rev > fwd;
    rep->chain_matched = rev > fwd ? rev : fwd;
    rep->chain_usable = pairs >= 1 && rep->chain_matched * 10 >= pairs * 6;
    for (int i = 0; i < n; i++) {
        URow *x = &r[i];
        int strength = x->chain_conflict;
        x->chain_conflict = 0;
        if (!x->valid) continue;
        int cdir = 0, chain_checked = 0;
        if (rep->chain_usable && x->balance_valid) {
            long long prev;
            int have_prev = 0;
            if (!rep->reverse_order) {
                if (i > 0 && r[i - 1].valid && r[i - 1].balance_valid) {
                    prev = r[i - 1].balance;
                    have_prev = 1;
                } else if (rep->has_open && (i == 0)) {
                    prev = rep->opening;
                    have_prev = 1;
                } else prev = 0;
            } else {
                if (i + 1 < n && r[i + 1].valid && r[i + 1].balance_valid) {
                    prev = r[i + 1].balance;
                    have_prev = 1;
                } else if (rep->has_open && i + 1 == n) {
                    prev = rep->opening;
                    have_prev = 1;
                } else prev = 0;
            }
            if (have_prev) {
                chain_checked = 1;
                long long d = x->balance - prev;
                if (llabs(d) == x->paise) {
                    x->chain_ok = 1;
                    cdir = d > 0 ? 2 : 1;
                } else x->chain_conflict = 1;
            }
        }
        int hdir = !strcmp(x->direction, "outgoing") ? 1 : !strcmp(x->direction, "incoming") ? 2
                                                                                             : 0;
        int final = hdir;
        snprintf(x->confidence, sizeof x->confidence, "medium");
        if (cdir && hdir && cdir == hdir) {
            final = hdir;
            snprintf(x->confidence, sizeof x->confidence, "high");
        } else if (cdir && hdir && cdir != hdir) {
            final = cdir;
            x->chain_conflict = 2;
            snprintf(x->confidence, sizeof x->confidence, "low");
        } else if (cdir) {
            final = cdir;
            snprintf(x->confidence, sizeof x->confidence, "high");
        } else if (hdir && strength >= 3 && !x->ambiguous) snprintf(x->confidence, sizeof x->confidence, rep->chain_usable ? "medium" : "high");
        else if (!hdir) snprintf(x->confidence, sizeof x->confidence, "low");
        snprintf(x->direction, sizeof x->direction, "%s", final == 1 ? "outgoing" : final == 2 ? "incoming"
                                                                                               : "");
        (void)chain_checked;
        uni_apply_rules(x);
        if (x->ambiguous == 1) {
            snprintf(x->confidence, sizeof x->confidence, "low");
            x->auto_ok = 0;
            snprintf(x->reason, sizeof x->reason, "Several amounts on this row: confirm the transaction amount");
        } else if (x->ambiguous == 2 && !rep->chain_usable) {
            snprintf(x->confidence, sizeof x->confidence, "low");
            x->auto_ok = 0;
            snprintf(x->reason, sizeof x->reason, "Two amounts, balance not verifiable: confirm amount and direction");
        }
        if (x->chain_conflict == 1) {
            snprintf(x->confidence, sizeof x->confidence, "low");
            x->auto_ok = 0;
            snprintf(x->reason, sizeof x->reason, "Running balance does not match this amount");
        }
        if (x->chain_conflict == 2) {
            x->auto_ok = 0;
            snprintf(x->reason, sizeof x->reason, "Direction tag disagrees with balance change");
        }
        if (!strcmp(x->confidence, "low")) x->auto_ok = 0;
    }
}

/* Reconcile row sums and balances with whatever the statement header states. */
void uni_reconcile(URow *r, int n, UReport *rep) {
    long long cr = 0, dr = 0;
    int good = 0, bad = 0;
    char note[256], a[32], b[32], notes[1536] = "";
    for (int i = 0; i < n; i++) {
        if (!r[i].valid) continue;
        if (!strcmp(r[i].direction, "incoming")) cr += r[i].paise;
        else if (!strcmp(r[i].direction, "outgoing")) dr += r[i].paise;
    }
    rep->sum_credit = cr;
    rep->sum_debit = dr;
    if (rep->has_hcredit) {
        uni_fmt_money(cr, a, sizeof a);
        uni_fmt_money(rep->hdr_credit, b, sizeof b);
        int ok = cr == rep->hdr_credit;
        ok ? good++ : bad++;
        snprintf(note, sizeof note, "Credits %s vs header %s: %s. ", a, b, ok ? "match" : "MISMATCH");
        strncat(notes, note, sizeof notes - strlen(notes) - 1);
    }
    if (rep->has_hdebit) {
        uni_fmt_money(dr, a, sizeof a);
        uni_fmt_money(rep->hdr_debit, b, sizeof b);
        int ok = dr == rep->hdr_debit;
        ok ? good++ : bad++;
        snprintf(note, sizeof note, "Debits %s vs header %s: %s. ", a, b, ok ? "match" : "MISMATCH");
        strncat(notes, note, sizeof notes - strlen(notes) - 1);
    }
    if (rep->has_open && rep->has_close && rep->has_hcredit && rep->has_hdebit) {
        int ok = rep->opening + rep->hdr_credit - rep->hdr_debit == rep->closing;
        ok ? good++ : bad++;
        snprintf(note, sizeof note, "Header equation opening + credits - debits = closing: %s. ", ok ? "holds" : "FAILS");
        strncat(notes, note, sizeof notes - strlen(notes) - 1);
    } else if (rep->has_open && rep->has_close && n > 0) {
        int ok = rep->opening + cr - dr == rep->closing;
        ok ? good++ : bad++;
        snprintf(note, sizeof note, "Opening + extracted credits - debits = closing: %s. ", ok ? "holds" : "FAILS");
        strncat(notes, note, sizeof notes - strlen(notes) - 1);
    }
    if (rep->chain_pairs > 0) {
        int ok = rep->chain_usable && rep->chain_matched == rep->chain_pairs;
        ok ? good++ : bad++;
        snprintf(note, sizeof note, "Running balance: %d of %d consecutive rows consistent (%s first). ", rep->chain_matched, rep->chain_pairs, rep->reverse_order ? "newest" : "oldest");
        strncat(notes, note, sizeof notes - strlen(notes) - 1);
        if (!ok && rep->chain_usable) {
            bad++;
            good--;
        }
    }
    if (bad) snprintf(rep->status, sizeof rep->status, "mismatch");
    else if (good) snprintf(rep->status, sizeof rep->status, "reconciled");
    else snprintf(rep->status, sizeof rep->status, "unverified");
    if (!notes[0]) snprintf(notes, sizeof notes, "No opening/closing balances, totals or running balances were found to verify against. ");
    snprintf(rep->notes, sizeof rep->notes, "%s", notes);
}

/* "05 Nov  Balance brought forward  1,204.10" is a balance, not a payment. Returns 1 when the row must be dropped. */
static int uni_balance_line(const URow *r, UReport *rep) {
    static const char *W[] = {"balance brought forward", "balance carried forward", "brought forward", "opening balance", "closing balance", "beginning balance", "ending balance", "start balance", "end balance", NULL};
    for (int i = 0; W[i]; i++) {
        if (!uni_ci_starts(r->desc, W[i])) continue;
        size_t l = strlen(W[i]);
        if (r->desc[l]) return 0; /* more text follows: do not guess */
        long long v = r->balance_valid ? r->balance : r->paise;
        int open = i == 0 || i == 2 || i == 3 || i == 5 || i == 7;
        if (open && !rep->has_open) {
            rep->opening = v;
            rep->has_open = 1;
        } else if (!open && i != 1 && !rep->has_close) {
            rep->closing = v;
            rep->has_close = 1;
        }
        return 1;
    }
    return 0;
}
/* One signed amount column: when some amounts carry a minus, the ones without it are money in. Card statements often use
   the opposite convention, so there an unsigned amount stays undecided and waits for review. */
static void uni_infer_signs(URow *r, int n, int is_card) {
    int minus = 0;
    for (int i = 0; i < n; i++) minus += r[i].valid && r[i].amt_sign == 1;
    if (!minus) return;
    for (int i = 0; i < n; i++) {
        if (!r[i].valid || !r[i].amt_sign) continue;
        if (is_card) {
            r[i].direction[0] = 0;
            r[i].chain_conflict = 0;
        } else if (r[i].amt_sign == 2) {
            snprintf(r[i].direction, sizeof r[i].direction, "incoming");
            r[i].chain_conflict = 2;
        }
    }
}

/* ------------------------------------------------------------ generic parser */
/* text is modified in place (split into lines). Returns number of rows (>=0). */
static int uni_parse_pass(char *text, URow *rows, int cap, UReport *rep, int dmy) {
    memset(rep, 0, sizeof *rep);
    snprintf(rep->provider, sizeof rep->provider, "generic");
    rep->dmy = dmy;
    int nl = 1;
    for (char *p = text; *p; p++)
        if (*p == '\n') nl++;
    char **lines = (char **)malloc(sizeof(char *) * (size_t)nl);
    int *pages = (int *)malloc(sizeof(int) * (size_t)nl);
    int *isrow = (int *)calloc((size_t)nl, sizeof(int));
    int *rowoff = (int *)calloc((size_t)nl, sizeof(int));
    if (!lines || !pages || !isrow || !rowoff) {
        free((void *)lines);
        free(pages);
        free(isrow);
        free(rowoff);
        return -1;
    }
    int is_card = uni_ci_find(text, "credit card") || uni_ci_find(text, "minimum payment") || uni_ci_find(text, "credit limit");
    int use_ff = strchr(text, '\f') != NULL, page = 1, count = 0, maxpage = 1;
    char *p = text;
    for (int i = 0; i < nl; i++) {
        char *q = strchr(p, '\n');
        if (q) *q = 0;
        size_t len = strlen(p);
        if (len && p[len - 1] == '\r') p[len - 1] = 0;
        while (*p == '\f') {
            page++;
            p++;
        }
        uni_normalize_line(p);
        if (!use_ff) {
            int pn = 0, pt = 0;
            const char *pg = uni_ci_find(p, "page ");
            if (pg && sscanf(pg + 5, "%d of %d", &pn, &pt) == 2 && pn > 0 && pt >= pn) page = pn;
        }
        lines[count] = p;
        pages[count] = page;
        {
            const char *nb = p;
            while (*nb == ' ') nb++;
            if (*nb && page > maxpage) maxpage = page;
        }
        count++;
        if (!q) break;
        p = q + 1;
    }
    nl = count;
    for (int i = 0; i < nl; i++) {
        char iso[11];
        int off = uni_row_start(lines[i], dmy, iso);
        isrow[i] = off > 0;
        rowoff[i] = off;
    }
    uni_summary(lines, nl, isrow, rep);
    rep->pages = maxpage;

    UCols cols;
    memset(&cols, 0, sizeof cols);
    UCols block_cols;
    memset(&block_cols, 0, sizeof block_cols);
    UBlock blk;
    memset(&blk, 0, sizeof blk);
    int n = 0, overflow = 0;
#define UNI_FLUSH()                                            \
    do {                                                       \
        if (blk.active) {                                      \
            if (n < cap) {                                     \
                uni_block_finish(&blk, &rows[n], &block_cols); \
                if (!uni_balance_line(&rows[n], rep)) n++;     \
            } else overflow = 1;                               \
            blk.active = 0;                                    \
        }                                                      \
    } while (0)
    for (int i = 0; i < nl && !overflow; i++) {
        const char *line = lines[i];
        UCols hdr;
        if (uni_parse_header(line, &hdr) && !isrow[i]) {
            UNI_FLUSH();
            cols = hdr;
            continue;
        }
        if (isrow[i]) {
            UNI_FLUSH();
            memset(&blk, 0, sizeof blk);
            char iso[11];
            uni_row_start(line, dmy, iso);
            memcpy(blk.date, iso, 11);
            blk.active = 1;
            blk.page = pages[i];
            blk.span = UNI_FNV_INIT;
            block_cols = cols;
            uni_block_line(&blk, line, rowoff[i], &cols);
            continue;
        }
        if (!blk.active) continue;
        const char *t = line;
        while (*t == ' ') t++;
        if (!*t) {
            if (blk.amounts_seen) UNI_FLUSH();
            continue;
        }
        if (uni_is_noise(line)) {
            UNI_FLUSH();
            continue;
        }
        if (blk.nlines >= 6) {
            UNI_FLUSH();
            continue;
        }
        uni_block_line(&blk, line, 0, &cols);
    }
    UNI_FLUSH();
#undef UNI_FLUSH
    free((void *)lines);
    free(pages);
    free(isrow);
    free(rowoff);
    if (overflow) return -2;
    uni_infer_signs(rows, n, is_card);
    /* Rows that had no usable amount are invalid; settle the rest. */
    uni_settle(rows, n, rep);
    uni_reconcile(rows, n, rep);
    rep->detected = n;
    for (int i = 0; i < n; i++) {
        if (!rows[i].valid) rep->invalid++;
        else if (!strcmp(rep->status, "mismatch")) { rows[i].auto_ok = 0; }
    }
    return n;
}

/* The latest full date in the text as yyyymmdd (the end of the statement period), or 0. */
static int uni_latest_date(const char *text, int dmy) {
    int best = 0;
    for (const char *p = text; *p; p++) {
        if (p > text && (isalnum((unsigned char)p[-1]) || p[-1] == '/' || p[-1] == '-' || p[-1] == '.')) continue;
        char iso[11];
        int n = uni_scan_date(p, dmy, iso);
        if (!n) continue;
        int v = atoi(iso) * 10000 + atoi(iso + 5) * 100 + atoi(iso + 8);
        if (v > best) best = v;
        p += n - 1;
    }
    return best;
}
/* Day/month evidence from "11/25 ..." at the start of lines. Sets *dmy. Returns 0 = none seen, 1 = seen but undecided, 2 = decided. */
static int uni_short_evidence(const char *text, int *dmy, int fallback) {
    int first = 0, second = 0, seen = 0;
    for (const char *p = text; p; p = strchr(p, '\n')) {
        while (*p == '\n' || *p == ' ' || *p == '\f') p++;
        int a, b, n1 = uni_digits(p, 2, &a), n2;
        if (!n1 || p[n1] != '/') continue;
        n2 = uni_digits(p + n1 + 1, 2, &b);
        if (!n2 || p[n1 + 1 + n2] != ' ') continue;
        seen++;
        first += a > 12;
        second += b > 12;
    }
    if (!seen) return 0;
    *dmy = second && !first ? 0 : first ? 1
                                        : fallback;
    return first || second ? 2 : 1;
}
int uni_parse_generic_opts(char *text, URow *rows, int cap, UReport *rep, const UOpts *opts) {
    int ambiguous = 0, fallback = opts ? opts->fallback : 1, order = opts ? opts->order : -1;
    uni_whole = opts && opts->whole;
    uni_localize_numbers(text);
    int dmy = order >= 0 ? order : uni_detect_dmy(text, fallback, &ambiguous);
    int end = uni_latest_date(text, dmy);
    char *copy = NULL;
    if (end) { /* keep an unsplit copy: a second pass is only needed when no row starts with a full date */
        size_t len = strlen(text);
        copy = (char *)malloc(len + 1);
        if (copy) memcpy(copy, text, len + 1);
    }
    uni_period_end = 0;
    int n = uni_parse_pass(text, rows, cap, rep, dmy), good = 0;
    for (int i = 0; i < n; i++) good += rows[i].valid;
    if (copy && n >= 0 && !good) {
        if (order < 0) {
            int ev = uni_short_evidence(copy, &dmy, dmy);
            if (ev) ambiguous = ev == 1 && ambiguous;
        }
        uni_period_end = end;
        n = uni_parse_pass(copy, rows, cap, rep, dmy);
        uni_period_end = 0;
        rep->yearless = 1;
    }
    free(copy);
    rep->date_ambiguous = ambiguous && n > 0;
    return n;
}
int uni_parse_generic(char *text, URow *rows, int cap, UReport *rep) { return uni_parse_generic_opts(text, rows, cap, rep, NULL); }

/* ------------------------------------------------- identity and fingerprints */
/* Stable external ids: provider + reference, or provider + fingerprint with an
   occurrence counter so two identical coffees on one day both import, while the
   same document imported twice produces identical ids. */
void uni_assign_identity(URow *r, int n, const char *provider) {
    for (int i = 0; i < n; i++) {
        if (r[i].external[0]) continue; /* adapters may set their own */
        int occ = 1;                    /* 1-based occurrence among identical keys earlier in the document */
        for (int j = 0; j < i; j++) {
            int same;
            if (r[i].ref[0]) same = r[j].ref[0] && !strcmp(r[j].ref, r[i].ref);
            else same = !r[j].ref[0] && !strcmp(r[j].date, r[i].date) && r[j].paise == r[i].paise &&
                        !strcmp(r[j].direction, r[i].direction) && !strcmp(r[j].desc, r[i].desc) &&
                        r[j].balance_valid == r[i].balance_valid && r[j].balance == r[i].balance;
            if (same) occ++;
        }
        if (r[i].ref[0]) {
            if (occ == 1) snprintf(r[i].external, sizeof r[i].external, "%s:ref:%s", provider, r[i].ref);
            else snprintf(r[i].external, sizeof r[i].external, "%s:ref:%s:%d", provider, r[i].ref, occ);
        } else {
            char norm[512];
            size_t k = 0;
            for (const char *s = r[i].desc; *s && k + 1 < sizeof norm; s++)
                if (isalnum((unsigned char)*s)) norm[k++] = (char)tolower((unsigned char)*s);
            norm[k] = 0;
            char key[900];
            snprintf(key, sizeof key, "%s|%lld|%s|%s", r[i].date, r[i].paise, r[i].direction, norm);
            if (r[i].balance_valid) {
                size_t L = strlen(key);
                snprintf(key + L, sizeof key - L, "|%lld", r[i].balance);
            }
            snprintf(r[i].external, sizeof r[i].external, "%s:fp:%016llx:%d", provider, (unsigned long long)uni_fnv(UNI_FNV_INIT, key), occ);
        }
    }
}
