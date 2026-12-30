/* Hides personal details in statement text while keeping its layout, for bug reports.

   The rule is an allow list, not a search for names: a word survives only when it is ordinary statement vocabulary
   (column titles, month names, payment types). Every other letter becomes x, and every digit that is not part of a date
   becomes another digit. So an unknown bank, name or reference is hidden without the app having to recognise it.
   Balances in the result do not add up; the parser only needs the shape. */
#include "app.h"

static const char VOCABULARY[] =
    " a account ac amount amt an and at available b balance bal bank banking beginning bf book booking branch brought by card carried cash cf charge charges cheque chq "
    "check checking closing code cr credit credited credits currency current customer cycle date dated day debit debited debits deposit deposits description details "
    "direct dr due end ending entry fee fees for forward from generated ifsc iban imps in interest instrument is limit mandate minimum mode money month name narration neft "
    "net new no nach number of on opening or order out page paid particulars payment payments period posted posting previous purchase rate ref reference refund remarks "
    "return reversal rtgs s salary savings sent serial sl sr start statement standing subtractions additions summary the this time to total totals transaction transactions "
    "transfer txn type tran upi utr value via withdrawal withdrawals withdrawn id received pos atm ecs swift bic sepa ach wire online mobile bill tax gst "
    "am pm jan feb mar apr may jun jul aug sep sept oct nov dec january february march april june july august september october november december "
    "datum buchungstag buchung wertstellung verwendungszweck betrag saldo soll haben lastschrift gutschrift umsatz kontostand kontoauszug fecha cargo abono importe concepto montant solde "
    "usd eur gbp inr rs aud cad chf ";

static int word_byte(unsigned char c) { return isalpha(c) || c >= 0x80; }
static int allowed(const char *w, size_t n) {
    char key[40];
    if (n == 0 || n > 30) return 0;
    key[0] = ' ';
    for (size_t i = 0; i < n; i++) {
        if ((unsigned char)w[i] >= 0x80) return 0;
        key[i + 1] = (char)tolower((unsigned char)w[i]);
    }
    key[n + 1] = ' ';
    key[n + 2] = 0;
    return strstr(VOCABULARY, key) != NULL;
}
/* Symbols written with several bytes that say something about the layout and nothing about the person */
static size_t keep_symbol(const unsigned char *s) {
    if (s[0] == 0xc2 && (s[1] == 0xa3 || s[1] == 0xa5 || s[1] == 0xa0)) return 2;                   /* pound, yen, no-break space */
    if (s[0] == 0xe2 && s[1] == 0x82 && (s[2] == 0xb9 || s[2] == 0xac)) return 3;                   /* rupee, euro */
    if (s[0] == 0xe2 && s[1] == 0x80 && (s[2] == 0xaf || (s[2] >= 0x90 && s[2] <= 0xa2))) return 3; /* dashes, quotes, bullet */
    if (s[0] == 0xe2 && s[1] == 0x88 && s[2] == 0x92) return 3;                                     /* minus */
    return 0;
}
void redact_text(char *text) {
    unsigned char seed[8] = {0};
    secure_random(seed, sizeof seed);
    uint64_t r = 88172645463325252ULL;
    for (int i = 0; i < 8; i++) r = (r ^ seed[i]) * 1099511628211ULL;
    r |= 1;
    char *w = text;
    for (char *p = text; *p;) {
        int start = p == text || !isalnum((unsigned char)p[-1]);
        if (start && isalnum((unsigned char)*p)) {
            char iso[11];
            int n = uni_scan_date(p, 1, iso);
            if (!n) n = uni_scan_date(p, 0, iso);
            if (n) { /* dates are what the reader most often gets wrong, so they stay */
                memmove(w, p, (size_t)n);
                w += n;
                p += n;
                continue;
            }
        }
        size_t k = keep_symbol((const unsigned char *)p);
        if (k) {
            memmove(w, p, k);
            w += k;
            p += k;
            continue;
        }
        if (word_byte((unsigned char)*p)) {
            size_t n = 0;
            int joined = p > text && (isdigit((unsigned char)p[-1]) || strchr("@._", p[-1]) != NULL);
            while (word_byte((unsigned char)p[n]) && !keep_symbol((const unsigned char *)p + n)) n++;
            joined |= isdigit((unsigned char)p[n]) || p[n] == '@' || p[n] == '_'; /* IDs, e-mail and UPI addresses */
            if (!joined && allowed(p, n)) {
                memmove(w, p, n);
                w += n;
            } else
                for (size_t i = 0; i < n; i++) {
                    unsigned char c = (unsigned char)p[i];
                    if (c < 0x80) *w++ = isupper(c) ? 'X' : 'x';
                    else if (c >= 0xc0) *w++ = 'x'; /* one x for each letter of any script */
                }
            p += n;
            continue;
        }
        if (isdigit((unsigned char)*p)) {
            /* 0.00 marks an empty debit or credit cell, so zeros in a zero amount stay */
            int zero = start && *p == '0' && p[1] == '.' && p[2] == '0' && p[3] == '0' && !isdigit((unsigned char)p[4]);
            if (zero) {
                memmove(w, p, 4);
                w += 4;
                p += 4;
                continue;
            }
            r ^= r << 13;
            r ^= r >> 7;
            r ^= r << 17;
            *w++ = (char)('1' + (r >> 20) % 9);
            p++;
            continue;
        }
        *w++ = *p++;
    }
    *w = 0;
}
int redact_api(const char *path, const char *method, const char *body) {
    if (strcmp(path, "/api/redact") || strcmp(method, "POST")) return 0;
    const size_t max = 2u << 20;
    char *text = malloc(max + 1);
    if (!text) {
        error("Not enough memory.");
        return 1;
    }
    const char *why = NULL;
    field(body, "text", text, max);
    if (!*text) {
        size_t cap = 10u << 20, n = 0;
        char *enc = malloc(cap);
        unsigned char *bytes = malloc(7u << 20);
        if (enc) field(body, "base64", enc, cap);
        if (!enc || !bytes) why = "Not enough memory.";
        else if (!decode64(enc, bytes, 7u << 20, &n) || n < 8 || memcmp(bytes, "%PDF-", 5)) why = "Choose a PDF up to 7 MB or a text file.";
        else {
            char in[1200], out[1200], err[300];
            snprintf(in, sizeof in, "%s/data/redact-%p.pdf", root, (void *)&text);
            snprintf(out, sizeof out, "%s/data/redact-%p.txt", root, (void *)&text);
            FILE *f = fopen(in, "wb");
            int wrote = f && fwrite(bytes, 1, n, f) == n;
            if (f) fclose(f);
            if (!wrote || !uni_run_pdftotext(in, out, err, sizeof err)) why = "The text of this PDF could not be read.";
            else {
                f = fopen(out, "rb");
                size_t got = f ? fread(text, 1, max, f) : 0;
                if (f) fclose(f);
                text[got] = 0;
            }
            remove(in);
            remove(out);
        }
        free(enc);
        free(bytes);
    }
    if (!why && strspn(text, " \r\n\t\f") == strlen(text)) why = "No text was found in this file. A scanned statement cannot be redacted here.";
    if (why) error(why);
    else {
        SBuf b = {0};
        redact_text(text);
        sb_add(&b, "{\"ok\":true,\"text\":");
        sb_json(&b, text);
        sb_add(&b, "}");
        if (b.failed) {
            sb_free(&b);
            error("Not enough memory.");
        } else resp_take(&b, "application/json");
    }
    free(text);
    return 1;
}
