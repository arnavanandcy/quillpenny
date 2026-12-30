/* Universal statement parser (pure C: no database, no network) */
#ifndef QP_PARSE_H
#define QP_PARSE_H
#include "platform.h"
#include <stdint.h>
#define UNI_MAX_ROWS 20000
#define UNI_FNV_INIT 1469598103934665603ULL
typedef struct {
    char date[11], desc[512], ref[96], external[160], kind[20], category[48];
    char reason[128], direction[9], confidence[8], span[17];
    long long paise, balance;
    int balance_valid, page, valid, auto_ok, chain_ok, chain_conflict, ai_cat, ambiguous;
    int amt_sign; /* amount column without Dr/Cr: 1 = printed with a minus, 2 = printed without a sign */
} URow;
typedef struct {
    char provider[16], status[16], notes[1536];
    int pages, detected, invalid, dmy, chain_pairs, chain_matched, reverse_order, chain_usable;
    int has_open, has_close, has_hcredit, has_hdebit;
    int date_ambiguous; /* 1 = every numeric date could be day/month or month/day */
    int yearless;       /* 1 = dates were printed without a year; it was taken from the statement period */
    long long opening, closing, hdr_credit, hdr_debit, sum_credit, sum_debit;
} UReport;
/* Reading options. order: -1 = detect, 0 = month first, 1 = day first. fallback: used when detection finds no evidence. */
typedef struct {
    int order, fallback, whole; /* whole: the currency has no decimal places, so amounts are printed as whole numbers */
} UOpts;
const char *uni_ci_find(const char *h, const char *n);
uint64_t uni_fnv(uint64_t h, const char *s);
void uni_normalize_line(char *s);
int uni_date_ok(int y, int m, int d, char *iso);
int uni_scan_date(const char *s, int dmy, char *iso);
int uni_parse_generic(char *text, URow *rows, int cap, UReport *rep);
int uni_parse_generic_opts(char *text, URow *rows, int cap, UReport *rep, const UOpts *opts);
void uni_localize_numbers(char *text);
void uni_apply_rules(URow *r);
void uni_reconcile(URow *r, int n, UReport *rep);
void uni_assign_identity(URow *r, int n, const char *provider);
#endif
