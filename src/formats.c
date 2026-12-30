/* Structured bank files: OFX/QFX, QIF, MT940 and CAMT.052/053 (pure C: no database, no network).

   These formats state the date, amount and direction of every entry in separate fields, so nothing is guessed from
   column positions. The C code still validates each value, and the opening and closing balance are checked when the
   file has them. A file in a currency other than the ledger's is held for review by the caller (jobs.c). */
#include "app.h"

typedef struct {
    URow *rows;
    int n, cap, overflow;
    UReport *rep;
} FOut;

/* ------------------------------------------------------------------ helpers */
static int f_starts(const char *s, const char *w) {
    for (; *w; s++, w++)
        if (tolower((unsigned char)*s) != tolower((unsigned char)*w)) return 0;
    return 1;
}
/* Appends src to dst with whitespace collapsed; adds one space between parts. */
static void f_append(char *dst, size_t cap, const char *src, size_t len) {
    size_t n = strlen(dst);
    int gap = n > 0;
    for (size_t i = 0; i < len && src[i]; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c <= ' ') {
            gap = n > 0;
            continue;
        }
        if (n + 3 >= cap) break;
        if (gap) dst[n++] = ' ';
        gap = 0;
        dst[n++] = (char)c;
    }
    while (n && ((unsigned char)dst[n - 1] & 0xC0) == 0x80 && n + 4 >= cap) n--; /* never end inside a UTF-8 character */
    if (n + 4 >= cap && n && (unsigned char)dst[n - 1] >= 0xC0) n--;
    dst[n] = 0;
}
/* Exact amount. dec is the decimal mark of the format, or 0 to work it out (QIF). Returns 0 for anything unexpected. */
static int f_amount(const char *s, char dec, long long *minor, int *neg) {
    char digits[32], frac[8] = "";
    int n = 0, f = 0;
    *neg = 0;
    while (*s == ' ') s++;
    if (*s == '-' || *s == '+') *neg = *s++ == '-';
    size_t len = strcspn(s, " \r\n\t");
    if (!len || len > 30) return 0;
    const char *mark = NULL;
    for (size_t i = 0; i < len; i++) {
        if (dec ? s[i] == dec : (s[i] == '.' || s[i] == ',') && len - i <= 3) mark = s + i;
    }
    for (size_t i = 0; i < len; i++) {
        if (isdigit((unsigned char)s[i])) {
            if (mark && s + i > mark) {
                if (f < 6) frac[f++] = s[i];
                else return 0;
            } else if (n < 13) digits[n++] = s[i];
            else return 0;
        } else if (s + i != mark && ((s[i] != ',' && s[i] != '.') || (mark && s + i > mark))) return 0;
    }
    if (!n && !f) return 0;
    for (int i = 2; i < f; i++)
        if (frac[i] != '0') return 0; /* more precision than the ledger keeps: do not round silently */
    digits[n] = 0;
    *minor = atoll(n ? digits : "0") * 100 + (f > 0 ? (frac[0] - '0') * 10 : 0) + (f > 1 ? frac[1] - '0' : 0);
    return 1;
}
static int f_two(const char *s) { return isdigit((unsigned char)s[0]) && isdigit((unsigned char)s[1]) ? (s[0] - '0') * 10 + s[1] - '0' : -1; }
/* yyyymmdd digits -> ISO date */
static int f_ymd8(const char *s, char iso[11]) {
    for (int i = 0; i < 8; i++)
        if (!isdigit((unsigned char)s[i])) return 0;
    snprintf(iso, 11, "%.4s-%.2s-%.2s", s, s + 4, s + 6);
    return valid_date(iso);
}
static URow *f_new(FOut *o) {
    if (o->n >= o->cap) {
        o->overflow = 1;
        return NULL;
    }
    URow *r = &o->rows[o->n++];
    memset(r, 0, sizeof *r);
    r->page = 1;
    return r;
}
/* Validation and the ordinary category rules; the direction comes straight from the file. */
static void f_finish(URow *r, long long minor, int outgoing, const char *raw, size_t rawlen) {
    r->paise = minor;
    snprintf(r->direction, sizeof r->direction, "%s", outgoing ? "outgoing" : "incoming");
    snprintf(r->confidence, sizeof r->confidence, "high");
    uint64_t h = UNI_FNV_INIT;
    for (size_t i = 0; i < rawlen; i++) h = (h ^ (unsigned char)raw[i]) * 1099511628211ULL;
    snprintf(r->span, sizeof r->span, "%016llx", (unsigned long long)h);
    if (!r->desc[0]) snprintf(r->desc, sizeof r->desc, outgoing ? "Payment (no description in file)" : "Receipt (no description in file)");
    r->valid = valid_date(r->date) && r->paise > 0;
    if (r->valid) uni_apply_rules(r);
}

/* --------------------------------------------------- tagged text (OFX, CAMT) */
/* First <name> between p and end: matches "<name>", "<name attr>" and never "<names>". Returns the '<' or NULL. */
static const char *f_tag(const char *p, const char *end, const char *name) {
    size_t n = strlen(name);
    for (; p < end; p++) {
        p = memchr(p, '<', (size_t)(end - p));
        if (!p) return NULL;
        if (p + n + 1 < end && f_starts(p + 1, name) && (p[n + 1] == '>' || p[n + 1] == ' ' || p[n + 1] == '\n' || p[n + 1] == '\r' || p[n + 1] == '\t')) return p;
    }
    return NULL;
}
/* Element <name>…</name>; sets the inner range. OFX 1.x leaves out closing tags of values, so a missing one ends at '<'. */
static int f_elem(const char *p, const char *end, const char *name, const char **in, const char **out) {
    const char *t = f_tag(p, end, name);
    if (!t) return 0;
    const char *b = memchr(t, '>', (size_t)(end - t));
    if (!b) return 0;
    char close[48];
    snprintf(close, sizeof close, "/%s", name);
    const char *e = f_tag(b, end, close);
    if (!e) {
        e = memchr(b, '<', (size_t)(end - b));
        if (!e) e = end;
    }
    *in = b + 1;
    *out = e;
    return 1;
}
static void f_utf8(char *out, size_t *j, size_t cap, unsigned cp) {
    if (cp < 32 || cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000) || *j + 5 >= cap) return;
    if (cp < 0x80) out[(*j)++] = (char)cp;
    else if (cp < 0x800) {
        out[(*j)++] = (char)(0xC0 | (cp >> 6));
        out[(*j)++] = (char)(0x80 | (cp & 63));
    } else if (cp < 0x10000) {
        out[(*j)++] = (char)(0xE0 | (cp >> 12));
        out[(*j)++] = (char)(0x80 | ((cp >> 6) & 63));
        out[(*j)++] = (char)(0x80 | (cp & 63));
    } else {
        out[(*j)++] = (char)(0xF0 | (cp >> 18));
        out[(*j)++] = (char)(0x80 | ((cp >> 12) & 63));
        out[(*j)++] = (char)(0x80 | ((cp >> 6) & 63));
        out[(*j)++] = (char)(0x80 | (cp & 63));
    }
}
/* Text of a simple element (first match in the range), entities decoded and trimmed. */
static int f_text(const char *p, const char *end, const char *name, char *out, size_t cap) {
    const char *a, *b;
    out[0] = 0;
    if (!f_elem(p, end, name, &a, &b)) return 0;
    const char *lt = memchr(a, '<', (size_t)(b - a));
    if (lt) b = lt;
    static const struct {
        const char *e;
        unsigned c;
    } E[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}, {"&nbsp;", ' '}};
    char tmp[1024];
    size_t j = 0;
    while (a < b && j + 6 < sizeof tmp) {
        if (*a == '&') {
            size_t i, len = 0;
            for (i = 0; i < sizeof E / sizeof E[0]; i++) {
                len = strlen(E[i].e);
                if ((size_t)(b - a) >= len && f_starts(a, E[i].e)) break;
            }
            if (i < sizeof E / sizeof E[0]) {
                f_utf8(tmp, &j, sizeof tmp, E[i].c);
                a += len;
                continue;
            }
            if (b - a > 3 && a[1] == '#') {
                char *stop;
                unsigned long cp = a[2] == 'x' || a[2] == 'X' ? strtoul(a + 3, &stop, 16) : strtoul(a + 2, &stop, 10);
                if (*stop == ';' && stop < b) {
                    f_utf8(tmp, &j, sizeof tmp, cp > 0x10FFFF ? 0 : (unsigned)cp);
                    a = stop + 1;
                    continue;
                }
            }
        }
        tmp[j++] = *a++;
    }
    tmp[j] = 0;
    f_append(out, cap, tmp, j);
    return out[0] != 0;
}

/* ---------------------------------------------------------------------- OFX */
static void ofx_parse(char *text, FOut *o, char currency[4]) {
    const char *end = text + strlen(text), *p = text, *acct_at = text, *kind_at = text, *bank_at = text;
    int card = 0;
    char v[256], acct[64] = "";
    if (f_text(text, end, "CURDEF", v, sizeof v) && strlen(v) == 3) memcpy(currency, v, 4);
    int statements = 0;
    long long ledger = 0;
    for (const char *s = text; (s = f_tag(s, end, "LEDGERBAL")) != NULL; s++) {
        int neg;
        if (f_text(s, end, "BALAMT", v, sizeof v) && f_amount(v, strchr(v, '.') ? '.' : ',', &ledger, &neg) && neg) ledger = -ledger;
        statements++;
    }
    if (statements == 1) {
        o->rep->closing = ledger;
        o->rep->has_close = 1;
    }
    while ((p = f_tag(p, end, "STMTTRN")) != NULL) {
        const char *next = f_tag(p + 1, end, "STMTTRN"), *stop, *list;
        if (!next) next = end;
        stop = f_tag(p + 1, next, "/STMTTRN");
        list = f_tag(p + 1, next, "/BANKTRANLIST");
        if (!stop) stop = next;
        if (list && list < stop) stop = list;
        /* the account this entry belongs to: the last one opened before it (each part of the file is scanned once) */
        for (const char *f; (f = f_tag(acct_at, p, "ACCTID")) != NULL; acct_at = f + 1) f_text(f, p, "ACCTID", acct, sizeof acct);
        if (acct_at < p) acct_at = p;
        for (const char *f; (f = f_tag(kind_at, p, "CCSTMTRS")) != NULL; kind_at = f + 1) card = 1;
        if (f_tag(bank_at, p, "STMTRS")) card = 0;
        bank_at = p;
        if (kind_at < p) kind_at = p;
        URow *r = f_new(o);
        if (!r) return;
        long long minor = 0;
        int neg = 0, ok = 0;
        if (f_text(p, stop, "DTPOSTED", v, sizeof v)) f_ymd8(v, r->date);
        if (f_text(p, stop, "TRNAMT", v, sizeof v)) ok = f_amount(v, strchr(v, '.') ? '.' : ',', &minor, &neg);
        char name[256], memo[384], type[32];
        if (!f_text(p, stop, "NAME", name, sizeof name)) f_text(p, stop, "PAYEE", name, sizeof name);
        f_text(p, stop, "MEMO", memo, sizeof memo);
        f_text(p, stop, "TRNTYPE", type, sizeof type);
        f_append(r->desc, sizeof r->desc, name, strlen(name));
        if (memo[0] && !uni_ci_find(name, memo)) {
            if (name[0] && uni_ci_find(memo, name)) r->desc[0] = 0; /* the memo already contains the name */
            f_append(r->desc, sizeof r->desc, memo, strlen(memo));
        }
        if (f_text(p, stop, "CHECKNUM", v, sizeof v)) {
            char c[300];
            snprintf(c, sizeof c, "(cheque %s)", v);
            f_append(r->desc, sizeof r->desc, c, strlen(c));
        }
        if (f_text(p, stop, "FITID", v, sizeof v)) snprintf(r->ref, sizeof r->ref, "%08llx-%.70s", (unsigned long long)(uni_fnv(UNI_FNV_INIT, acct) & 0xffffffffULL), v);
        f_finish(r, ok ? minor : 0, neg, p, (size_t)(stop - p));
        if (r->valid && !strcmp(type, "XFER")) {
            snprintf(r->kind, sizeof r->kind, "transfer");
            snprintf(r->category, sizeof r->category, "Other");
            snprintf(r->reason, sizeof r->reason, "Marked as a transfer in the bank file");
            r->auto_ok = 1;
        } else if (r->valid && card && !neg) { /* money in on a card is a payment of the bill or a refund, not income */
            snprintf(r->kind, sizeof r->kind, "unknown");
            snprintf(r->reason, sizeof r->reason, "Credit on a card account: bill payment or refund?");
            r->auto_ok = 0;
        }
        p = stop > p ? stop : p + 1;
    }
}

/* ---------------------------------------------------------------------- QIF */
/* QIF dates: 11/25/2026, 11/25/26, 11/25'26, 25.11.2026, 2026-11-25; spaces may pad single digits. Order: dmy. */
static int qif_date(const char *s, int dmy, char iso[11], int *a, int *b) {
    int v[3] = {0, 0, 0}, len[3] = {0, 0, 0}, k = 0;
    for (; *s && *s != '\n' && *s != '\r'; s++) {
        if (isdigit((unsigned char)*s)) {
            if (++len[k] > 4) return 0;
            v[k] = v[k] * 10 + (*s - '0');
        } else if (*s == '/' || *s == '-' || *s == '.' || *s == '\'') {
            if (!len[k] || k == 2) return 0;
            k++;
        } else if (*s != ' ') return 0;
    }
    if (k != 2 || !len[2]) return 0;
    if (len[0] == 4) {
        *a = *b = 0;
        return uni_date_ok(v[0], v[1], v[2], iso);
    }
    *a = v[0];
    *b = v[1];
    int y = len[2] <= 2 ? (v[2] < 70 ? 2000 : 1900) + v[2] : v[2];
    return uni_date_ok(y, dmy ? v[1] : v[0], dmy ? v[0] : v[1], iso);
}
static void qif_parse(char *text, FOut *o, const UOpts *opts) {
    int dmy = opts->order, first = 0, second = 0, unsure = 0, cash = 0, a, b;
    char iso[11];
    if (dmy < 0) {
        for (const char *p = text; p; p = strchr(p, '\n')) {
            while (*p == '\n' || *p == '\r') p++;
            a = b = 0;
            if (*p != 'D') continue;
            if (!qif_date(p + 1, 1, iso, &a, &b)) qif_date(p + 1, 0, iso, &a, &b);
            if (a > 12) first++;
            else if (b > 12) second++;
            else if (a != b) unsure++;
        }
        dmy = second && !first ? 0 : first ? 1
                                           : opts->fallback;
        o->rep->date_ambiguous = !first && !second && unsure;
    }
    o->rep->dmy = dmy;
    URow *r = NULL;
    const char *start = NULL;
    long long minor = 0;
    int neg = 0, ok = 0;
    char payee[256] = "", memo[384] = "", cat[128] = "";
    for (char *p = text; p && *p;) {
        char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        while (len && (p[len - 1] == '\r' || p[len - 1] == ' ')) len--;
        char line[512];
        snprintf(line, sizeof line, "%.*s", (int)(len < 500 ? len : 500), p);
        if (line[0] == '!') {
            /* only real account registers hold payments: skip category lists, securities and account lists */
            cash = f_starts(line, "!type:bank") || f_starts(line, "!type:ccard") || f_starts(line, "!type:cash") || f_starts(line, "!type:oth");
            if (f_starts(line, "!option") || f_starts(line, "!clear")) cash = 0;
            r = NULL;
        } else if (cash && line[0] == '^') {
            if (r) {
                f_append(r->desc, sizeof r->desc, payee, strlen(payee));
                if (memo[0] && !uni_ci_find(payee, memo)) f_append(r->desc, sizeof r->desc, memo, strlen(memo));
                f_finish(r, ok ? minor : 0, neg, start, (size_t)(p - start));
                if (r->valid && cat[0] == '[') {
                    snprintf(r->kind, sizeof r->kind, "transfer");
                    snprintf(r->category, sizeof r->category, "Other");
                    snprintf(r->reason, sizeof r->reason, "Marked as a transfer in the bank file");
                    r->auto_ok = 1;
                }
                if (r->valid && f_starts(payee, "opening balance")) o->n--; /* "Opening Balance" is not a payment */
            }
            r = NULL;
        } else if (cash && line[0]) {
            if (!r) {
                r = f_new(o);
                if (!r) return;
                start = p;
                minor = 0;
                ok = neg = 0;
                payee[0] = memo[0] = cat[0] = 0;
            }
            if (line[0] == 'D') qif_date(line + 1, dmy, r->date, &a, &b);
            else if (line[0] == 'T' || (line[0] == 'U' && !ok)) ok = f_amount(line + 1, 0, &minor, &neg);
            else if (line[0] == 'P') snprintf(payee, sizeof payee, "%.250s", line + 1);
            else if (line[0] == 'M') snprintf(memo, sizeof memo, "%.380s", line + 1);
            else if (line[0] == 'L') snprintf(cat, sizeof cat, "%.120s", line + 1);
        }
        p = nl ? nl + 1 : NULL;
    }
    if (r) o->n--; /* a record without its closing ^ is incomplete */
}

/* -------------------------------------------------------------------- MT940 */
/* ":86:" text. German banks use ?20..?29 and ?60..?63 for the purpose and ?32/?33 for the other party. */
static void mt_info(const char *s, char *out, size_t cap) {
    out[0] = 0;
    const char *q = strchr(s, '?');
    if (q && f_two(q + 1) >= 0 && q - s <= 4) {
        char name[128] = "", use[512] = "";
        while (q) {
            int code = f_two(q + 1);
            const char *e = q + 1;
            while ((e = strchr(e, '?')) && f_two(e + 1) < 0) e++;
            size_t len = e ? (size_t)(e - q) : strlen(q);
            if (len > 3) {
                /* the bank cuts long text into fixed-size parts, in the middle of words: join them without a space */
                char *dst = code == 32 || code == 33 ? name : (code >= 20 && code <= 29) || (code >= 60 && code <= 63) ? use
                                                                                                                       : NULL;
                size_t room = dst == name ? sizeof name : sizeof use, k = dst ? strlen(dst) : 0;
                for (size_t i = 3; dst && i < len && k + 1 < room; i++)
                    if (q[i] != '\n' && q[i] != '\r') dst[k++] = q[i];
                if (dst) dst[k] = 0;
            }
            q = e;
        }
        f_append(out, cap, name, strlen(name));
        f_append(out, cap, use, strlen(use));
        return;
    }
    f_append(out, cap, s, strlen(s));
}
/* ":60F:C261101EUR1234,56" -> signed balance */
static int mt_balance(const char *s, long long *v, char currency[4]) {
    int neg = *s == 'D';
    if ((*s != 'C' && *s != 'D') || strlen(s) < 11) return 0;
    for (int i = 0; i < 3; i++)
        if (!isalpha((unsigned char)s[7 + i])) return 0;
    memcpy(currency, s + 7, 3);
    currency[3] = 0;
    int ignore;
    if (!f_amount(s + 10, ',', v, &ignore)) return 0;
    if (neg) *v = -*v;
    return 1;
}
static void mt_entry(const char *s, const char *info, FOut *o) {
    URow *r = f_new(o);
    if (!r) return;
    const char *raw = s;
    long long minor = 0;
    int ok = 0, out = 0, neg, reversal = 0;
    if (strlen(s) > 8 && f_two(s) >= 0 && f_two(s + 2) >= 0 && f_two(s + 4) >= 0) {
        snprintf(r->date, sizeof r->date, "20%.2s-%.2s-%.2s", s, s + 2, s + 4);
        const char *p = s + 6;
        if (f_two(p) >= 0 && f_two(p + 2) >= 0) p += 4; /* entry date */
        reversal = *p == 'R';
        if (reversal) p++;
        if (*p == 'C' || *p == 'D') {
            out = (*p == 'D') != reversal; /* RD gives money back, RC takes it back */
            p++;
            if (isalpha((unsigned char)*p)) p++; /* funds code */
            char amt[24];
            size_t n = strspn(p, "0123456789,");
            if (n && n < sizeof amt) {
                memcpy(amt, p, n);
                amt[n] = 0;
                ok = f_amount(amt, ',', &minor, &neg);
            }
        }
    }
    mt_info(info, r->desc, sizeof r->desc);
    if (!r->desc[0]) { /* no :86: line: use the supplementary details line of :61: */
        const char *nl = strchr(s, '\n');
        if (nl) f_append(r->desc, sizeof r->desc, nl, strlen(nl));
    }
    f_finish(r, ok ? minor : 0, out, raw, strlen(raw));
    if (r->valid && reversal && !out) { /* a returned debit is money back, not income */
        snprintf(r->kind, sizeof r->kind, "refund");
        snprintf(r->reason, sizeof r->reason, "Reversed debit in the bank file");
        r->auto_ok = 1;
    }
}
static void mt940_parse(char *text, FOut *o, char currency[4]) {
    char *entry = NULL, *info = NULL, cur[4] = "";
    static char empty[1] = "";
    int opens = 0, broken = 0;
    long long v = 0;
    for (char *p = text; p;) {
        /* one field: from ":xx:" at a line start to the next such line, or "-" / "-}" (end of the message) */
        char *next = p;
        while ((next = strchr(next, '\n')) != NULL) {
            next++;
            if ((next[0] == ':' && isdigit((unsigned char)next[1]) && isdigit((unsigned char)next[2]) && (next[3] == ':' || (next[3] && next[4] == ':'))) ||
                (next[0] == '-' && (next[1] == '}' || next[1] == '\r' || next[1] == '\n' || !next[1]))) break;
        }
        if (next) next[-1] = 0;
        size_t len = strlen(p);
        while (len && (p[len - 1] == '\r' || p[len - 1] == '\n' || p[len - 1] == ' ')) p[--len] = 0;
        if (!strncmp(p, ":61:", 4)) {
            if (entry) mt_entry(entry, info ? info : empty, o);
            entry = p + 4;
            info = NULL;
        } else if (!strncmp(p, ":86:", 4)) {
            if (entry && !info) info = p + 4;
        } else {
            if (entry) mt_entry(entry, info ? info : empty, o);
            entry = NULL;
            if (!strncmp(p, ":60F:", 5) || !strncmp(p, ":60M:", 5)) {
                if (mt_balance(p + 5, &v, cur)) {
                    if (!opens++) {
                        o->rep->opening = v;
                        o->rep->has_open = 1;
                    } else if (!o->rep->has_close || o->rep->closing != v) broken = 1; /* another account, or a missing page */
                    if (!currency[0]) memcpy(currency, cur, 4);
                }
            } else if ((!strncmp(p, ":62F:", 5) || !strncmp(p, ":62M:", 5)) && mt_balance(p + 5, &v, cur)) {
                o->rep->closing = v;
                o->rep->has_close = 1;
            }
        }
        if (o->overflow) return;
        p = next;
    }
    if (entry) mt_entry(entry, info ? info : empty, o);
    if (broken) o->rep->has_open = o->rep->has_close = 0;
}

/* --------------------------------------------------------------------- CAMT */
static void camt_strip_prefixes(char *text) {
    char *w = text;
    for (char *r = text; *r;) {
        *w++ = *r;
        if (*r++ != '<') continue;
        if (*r == '/') *w++ = *r++;
        size_t n = strcspn(r, ":> \t\r\n/");
        if (r[n] == ':') r += n + 1;
    }
    *w = 0;
}
static int camt_amount(const char *p, const char *end, long long *v, char currency[4]) {
    char s[64];
    int neg;
    const char *t = f_tag(p, end, "Amt");
    if (!t || !f_text(t, end, "Amt", s, sizeof s) || !f_amount(s, '.', v, &neg) || neg) return 0;
    const char *gt = memchr(t, '>', (size_t)(end - t)), *c = t;
    while (gt && c + 8 < gt && strncmp(c, "Ccy=", 4)) c++;
    if (gt && c + 8 < gt && !currency[0]) {
        memcpy(currency, c + 5, 3);
        currency[3] = 0;
    }
    return 1;
}
static int camt_debit(const char *p, const char *end) {
    char s[16];
    return f_text(p, end, "CdtDbtInd", s, sizeof s) && !strcmp(s, "DBIT");
}
static void camt_parse(char *text, FOut *o, char currency[4]) {
    camt_strip_prefixes(text);
    const char *end = text + strlen(text), *a, *b;
    int opens = 0, closes = 0;
    for (const char *p = text; f_elem(p, end, "Bal", &a, &b); p = b) {
        char cd[16];
        long long v;
        if (!f_text(a, b, "Cd", cd, sizeof cd) || !camt_amount(a, b, &v, currency)) continue;
        if (camt_debit(a, b)) v = -v;
        if (!strcmp(cd, "OPBD") || !strcmp(cd, "PRCD")) {
            if (!opens++) o->rep->opening = v;
        } else if (!strcmp(cd, "CLBD")) {
            closes++;
            o->rep->closing = v;
        }
    }
    o->rep->has_open = opens == 1 && closes == 1; /* several statements in one file: balances cannot be paired safely */
    o->rep->has_close = o->rep->has_open;
    for (const char *p = text; f_elem(p, end, "Ntry", &a, &b); p = b) {
        char s[512];
        const char *da, *db, *ta, *tb;
        /* pending entries can still change: leave them for the next statement (v8 files wrap the code in <Cd>) */
        if (f_elem(a, b, "Sts", &da, &db)) {
            char sts[32];
            snprintf(sts, sizeof sts, "%.*s", (int)(db - da < 31 ? db - da : 31), da);
            if (strstr(sts, "PDNG")) continue;
        }
        URow *r = f_new(o);
        if (!r) return;
        long long minor = 0;
        int ok = camt_amount(a, b, &minor, currency), out = camt_debit(a, b);
        if (f_elem(a, b, "BookgDt", &da, &db) || f_elem(a, b, "ValDt", &da, &db)) {
            if (f_text(da, db, "Dt", s, sizeof s) || f_text(da, db, "DtTm", s, sizeof s)) {
                snprintf(r->date, sizeof r->date, "%.10s", s);
                if (!valid_date(r->date)) r->date[0] = 0;
            }
        }
        if (f_elem(a, b, "TxDtls", &ta, &tb)) {
            if (f_elem(ta, tb, out ? "Cdtr" : "Dbtr", &da, &db) && f_text(da, db, "Nm", s, sizeof s)) f_append(r->desc, sizeof r->desc, s, strlen(s));
            for (const char *u = ta; f_elem(u, tb, "Ustrd", &da, &db); u = db)
                if (f_text(u, tb, "Ustrd", s, sizeof s)) f_append(r->desc, sizeof r->desc, s, strlen(s));
        }
        if (!r->desc[0] && f_text(a, b, "AddtlNtryInf", s, sizeof s)) f_append(r->desc, sizeof r->desc, s, strlen(s));
        if (f_text(a, b, "AcctSvcrRef", s, sizeof s) && strcmp(s, "NOTPROVIDED") && strcmp(s, "NONREF")) snprintf(r->ref, sizeof r->ref, "%.90s", s);
        f_finish(r, ok ? minor : 0, out, a, (size_t)(b - a));
    }
}

/* ----------------------------------------------------------------- dispatch */
int fmt_detect(const char *text) {
    if ((unsigned char)text[0] == 0xef && (unsigned char)text[1] == 0xbb && (unsigned char)text[2] == 0xbf) text += 3;
    while (isspace((unsigned char)*text)) text++;
    if (*text == '!' && (f_starts(text, "!type:") || f_starts(text, "!account") || f_starts(text, "!option:"))) return FMT_QIF;
    if ((f_starts(text, "OFXHEADER") || *text == '<') && uni_ci_find(text, "<OFX>")) return FMT_OFX;
    if (*text == '<' && (strstr(text, "BkToCstmrStmt") || strstr(text, "BkToCstmrAcctRpt"))) return FMT_CAMT;
    if (*text == ':' || *text == '{' || !strncmp(text, "STARTUMSE", 9) || strstr(text, "\n:20:")) {
        const char *b = strstr(text, ":60F:");
        if (!b) b = strstr(text, ":60M:");
        if (b && strstr(text, ":25:")) return FMT_MT940;
    }
    return FMT_NONE;
}
const char *fmt_label(int fmt) {
    static const char *const L[] = {"generic", "ofx", "qif", "mt940", "camt"};
    return L[fmt >= FMT_NONE && fmt <= FMT_CAMT ? fmt : 0];
}
int fmt_parse(int fmt, char *text, URow *rows, int cap, UReport *rep, const UOpts *opts, char currency[4]) {
    FOut o = {rows, 0, cap, 0, rep};
    memset(rep, 0, sizeof *rep);
    snprintf(rep->provider, sizeof rep->provider, "%s", fmt_label(fmt));
    currency[0] = 0;
    if (fmt == FMT_OFX) ofx_parse(text, &o, currency);
    else if (fmt == FMT_QIF) qif_parse(text, &o, opts);
    else if (fmt == FMT_MT940) mt940_parse(text, &o, currency);
    else if (fmt == FMT_CAMT) camt_parse(text, &o, currency);
    if (o.overflow) return -2;
    rep->pages = 1;
    rep->detected = o.n;
    uni_reconcile(rows, o.n, rep);
    if (!rep->has_open || !rep->has_close) {
        snprintf(rep->status, sizeof rep->status, "unverified");
        snprintf(rep->notes, sizeof rep->notes, "Dates, amounts and directions are separate fields in this file. It has no pair of opening and closing balances to check the total against.");
    }
    for (int i = 0; i < o.n; i++) {
        if (!rows[i].valid) rep->invalid++;
        else if (!strcmp(rep->status, "mismatch")) rows[i].auto_ok = 0;
    }
    uni_assign_identity(rows, o.n, fmt_label(fmt));
    return o.n;
}
