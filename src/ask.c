/* The suggestion buttons on the Insights page.

   Every number is calculated here with SQL and integer arithmetic. The local model, when it is running, only receives the
   finished sentences and is asked to explain them. The page shows the calculated facts first in any case.

   A fact is a sentence template with typed arguments, for example "You spent {0} in {1}." with an amount and a month.
   The page fills in the arguments in the user's currency, number format and language; the model gets plain English. */
#include "app.h"
#include <stdarg.h>

typedef struct {
    SBuf json, plain;
    int n;
    char cur[16];
} Facts;

/* spec: one letter per argument. m = money (long long), n = whole number (int), p = percent (int), d = month (string),
   c = category name (string, translated by the page), s = text from the ledger (string, never translated) */
static void fact(Facts *f, const char *tpl, const char *spec, ...) {
    va_list ap;
    char args[6][700];
    size_t k = strlen(spec);
    sb_add(&f->json, f->n++ ? ",{\"t\":" : "{\"t\":");
    sb_json(&f->json, tpl);
    sb_add(&f->json, ",\"a\":[");
    va_start(ap, spec);
    for (size_t i = 0; i < k && i < 6; i++) {
        if (i) sb_add(&f->json, ",");
        sb_addf(&f->json, "{\"%c\":", spec[i]);
        if (spec[i] == 'm') {
            long long v = va_arg(ap, long long);
            money_text(args[i], sizeof args[i], f->cur, v);
            sb_addf(&f->json, "%lld", v);
        } else if (spec[i] == 'n' || spec[i] == 'p') {
            int v = va_arg(ap, int);
            snprintf(args[i], sizeof args[i], spec[i] == 'p' ? "%d%%" : "%d", v);
            sb_addf(&f->json, "%d", v);
        } else {
            const char *v = va_arg(ap, const char *);
            snprintf(args[i], sizeof args[i], "%.600s", v);
            sb_json(&f->json, args[i]);
        }
        sb_add(&f->json, "}");
    }
    va_end(ap);
    sb_add(&f->json, "]}");
    for (const char *p = tpl; *p; p++) {
        if (*p == '{' && isdigit((unsigned char)p[1]) && p[2] == '}' && (size_t)(p[1] - '0') < k) {
            sb_add(&f->plain, args[p[1] - '0']);
            p += 2;
        } else sb_addn(&f->plain, p, 1);
    }
    sb_add(&f->plain, "\n");
}
/* First column of a query with up to three text parameters; 0 when there is no row. */
static long long sum_of(const char *sql, const char *a, const char *b, const char *c) {
    sqlite3_stmt *q = NULL;
    long long v = 0;
    const char *arg[3] = {a, b, c};
    if (sqlite3_prepare_v2(db, sql, -1, &q, 0) != SQLITE_OK) return 0;
    for (int i = 0; i < 3 && arg[i]; i++) sqlite3_bind_text(q, i + 1, arg[i], -1, SQLITE_TRANSIENT);
    if (sqlite3_step(q) == SQLITE_ROW) v = sqlite3_column_int64(q, 0);
    sqlite3_finalize(q);
    return v;
}
static void month_add(const char *m, int delta, char out[8]) {
    unsigned v = (unsigned)(atoi(m) * 12 + atoi(m + 5) - 1 + delta); /* the caller checked m: the year is at least 1900 */
    snprintf(out, 8, "%04u-%02u", (v / 12) % 10000, v % 12 + 1);
}
static int pct(long long part, long long whole) { return whole > 0 ? (int)((part * 200 + whole) / (whole * 2)) : 0; }

#define SPENT "SELECT COALESCE(SUM(amount_minor),0) FROM ask_tx WHERE type='expense' AND substr(date,1,7)=?"
#define EARNED "SELECT COALESCE(SUM(amount_minor),0) FROM ask_tx WHERE type='income' AND substr(date,1,7)=?"
#define SPENT_IN SPENT " AND category=?"

static void ask_top(Facts *f, const char *m, const char *prev) {
    long long total = sum_of(SPENT, m, NULL, NULL);
    fact(f, "You spent {0} in {1}.", "md", total, m);
    sqlite3_stmt *q = NULL;
    char top[200] = "";
    if (sqlite3_prepare_v2(db, "SELECT category,SUM(amount_minor),COUNT(*) FROM ask_tx WHERE type='expense' AND substr(date,1,7)=? GROUP BY category ORDER BY 2 DESC,1 LIMIT 5", -1, &q, 0) == SQLITE_OK) {
        sqlite3_bind_text(q, 1, m, -1, SQLITE_TRANSIENT);
        while (sqlite3_step(q) == SQLITE_ROW) {
            const char *c = (const char *)sqlite3_column_text(q, 0);
            long long v = sqlite3_column_int64(q, 1);
            if (!top[0]) {
                snprintf(top, sizeof top, "%s", c);
                fact(f, "{0} is the largest category: {1}, which is {2} of your spending. Payments: {3}.", "cmpn", c, v, pct(v, total), sqlite3_column_int(q, 2));
            } else fact(f, "{0}: {1} ({2}).", "cmp", c, v, pct(v, total));
        }
    }
    if (q) sqlite3_finalize(q);
    if (!top[0]) return;
    q = NULL;
    if (sqlite3_prepare_v2(db, "SELECT description,amount_minor FROM ask_tx WHERE type='expense' AND substr(date,1,7)=? AND category=? ORDER BY amount_minor DESC,id LIMIT 1", -1, &q, 0) == SQLITE_OK) {
        sqlite3_bind_text(q, 1, m, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 2, top, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(q) == SQLITE_ROW) fact(f, "The largest single payment in {0} was {1} to \"{2}\".", "cms", top, (long long)sqlite3_column_int64(q, 1), sqlite3_column_text(q, 0));
    }
    if (q) sqlite3_finalize(q);
    long long now = sum_of(SPENT_IN, m, top, NULL), before = sum_of(SPENT_IN, prev, top, NULL);
    if (before && now != before) fact(f, now > before ? "{0} went up by {1} compared with {2}." : "{0} went down by {1} compared with {2}.", "cmd", top, llabs(now - before), prev);
}
static void ask_compare(Facts *f, const char *m, const char *prev) {
    long long s1 = sum_of(SPENT, m, NULL, NULL), s0 = sum_of(SPENT, prev, NULL, NULL), i1 = sum_of(EARNED, m, NULL, NULL), i0 = sum_of(EARNED, prev, NULL, NULL);
    if (!s0 && !i0) {
        fact(f, "There are no transactions in {0} to compare with.", "d", prev);
        fact(f, "You spent {0} in {1}.", "md", s1, m);
        return;
    }
    fact(f, "Spending was {0} in {1} and {2} in {3}.", "mdmd", s1, m, s0, prev);
    if (s1 == s0) fact(f, "Spending did not change.", "");
    else if (s0) fact(f, s1 > s0 ? "That is {0} more ({1})." : "That is {0} less ({1}).", "mp", llabs(s1 - s0), pct(llabs(s1 - s0), s0));
    fact(f, "Income was {0} in {1} and {2} in {3}.", "mdmd", i1, m, i0, prev);
    sqlite3_stmt *q = NULL;
    const char *sql = "SELECT category,SUM(CASE WHEN substr(date,1,7)=?1 THEN amount_minor ELSE 0 END) a,SUM(CASE WHEN substr(date,1,7)=?2 THEN amount_minor ELSE 0 END) b FROM ask_tx WHERE type='expense' AND substr(date,1,7) IN (?1,?2) GROUP BY category HAVING a!=b ORDER BY abs(a-b) DESC,category LIMIT 4";
    if (sqlite3_prepare_v2(db, sql, -1, &q, 0) == SQLITE_OK) {
        sqlite3_bind_text(q, 1, m, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 2, prev, -1, SQLITE_TRANSIENT);
        while (sqlite3_step(q) == SQLITE_ROW) {
            long long a = sqlite3_column_int64(q, 1), b = sqlite3_column_int64(q, 2);
            fact(f, a > b ? "{0} went up by {1}: {2} now, {3} before." : "{0} went down by {1}: {2} now, {3} before.", "cmmm", sqlite3_column_text(q, 0), llabs(a - b), a, b);
        }
    }
    if (q) sqlite3_finalize(q);
}
static void ask_save(Facts *f, const char *m) {
    long long spent = sum_of(SPENT, m, NULL, NULL), income = sum_of(EARNED, m, NULL, NULL);
    char from[8], to[8];
    month_add(m, -3, from);
    month_add(m, -1, to);
    if (income > spent) fact(f, "In {0} you kept {1} of your income, which is {2}.", "dmp", m, income - spent, pct(income - spent, income));
    else if (income) fact(f, "In {0} you spent {1} more than you earned.", "dm", m, spent - income);
    else fact(f, "You spent {0} in {1}.", "md", spent, m);
    sqlite3_stmt *q = NULL;
    int before = f->n;
    /* categories above their own average of the three months before (months without records are not counted) */
    int months = (int)sum_of("SELECT COUNT(DISTINCT substr(date,1,7)) FROM ask_tx WHERE type='expense' AND substr(date,1,7) BETWEEN ? AND ?", from, to, NULL);
    const char *sql = "SELECT category,SUM(CASE WHEN substr(date,1,7)=?1 THEN amount_minor ELSE 0 END) a,SUM(CASE WHEN substr(date,1,7)!=?1 THEN amount_minor ELSE 0 END)/?4 b FROM ask_tx WHERE type='expense' AND substr(date,1,7) BETWEEN ?2 AND ?1 GROUP BY category HAVING b>0 AND a*10>b*11 ORDER BY a-b DESC LIMIT 3";
    if (months > 0 && sqlite3_prepare_v2(db, sql, -1, &q, 0) == SQLITE_OK) {
        sqlite3_bind_text(q, 1, m, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 2, from, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(q, 4, months);
        while (sqlite3_step(q) == SQLITE_ROW) {
            long long a = sqlite3_column_int64(q, 1), b = sqlite3_column_int64(q, 2);
            fact(f, "{0} is {1} above its recent monthly average of {2}. Going back to the average saves that much.", "cmm", sqlite3_column_text(q, 0), a - b, b);
        }
    }
    if (q) sqlite3_finalize(q);
    q = NULL;
    if (sqlite3_prepare_v2(db, "SELECT b.category,b.limit_minor,SUM(t.amount_minor) s FROM budgets b JOIN ask_tx t ON t.category=b.category AND t.type='expense' AND substr(t.date,1,7)=b.month WHERE b.month=? GROUP BY b.id HAVING s>b.limit_minor ORDER BY s-b.limit_minor DESC LIMIT 3", -1, &q, 0) == SQLITE_OK) {
        sqlite3_bind_text(q, 1, m, -1, SQLITE_TRANSIENT);
        while (sqlite3_step(q) == SQLITE_ROW) fact(f, "{0} is over its budget of {1} by {2}.", "cmm", sqlite3_column_text(q, 0), (long long)sqlite3_column_int64(q, 1), (long long)(sqlite3_column_int64(q, 2) - sqlite3_column_int64(q, 1)));
    }
    if (q) sqlite3_finalize(q);
    q = NULL;
    if (sqlite3_prepare_v2(db, "SELECT description,COUNT(*) c,SUM(amount_minor) FROM ask_tx WHERE type='expense' AND substr(date,1,7)=? AND category NOT IN ('Bills','Education','Health') GROUP BY lower(description) HAVING c>=3 ORDER BY 3 DESC LIMIT 2", -1, &q, 0) == SQLITE_OK) {
        sqlite3_bind_text(q, 1, m, -1, SQLITE_TRANSIENT);
        while (sqlite3_step(q) == SQLITE_ROW) fact(f, "You paid \"{0}\" {1} times, {2} in total. Skipping one in three saves about {3}.", "snmm", sqlite3_column_text(q, 0), sqlite3_column_int(q, 1), (long long)sqlite3_column_int64(q, 2), (long long)sqlite3_column_int64(q, 2) / 3);
    }
    if (q) sqlite3_finalize(q);
    q = NULL;
    /* day-to-day categories only: rent, fees and medicine are not things to "cut by 10%" */
    if (sqlite3_prepare_v2(db, "SELECT category,SUM(amount_minor) FROM ask_tx WHERE type='expense' AND substr(date,1,7)=? AND category IN ('Food','Shopping','Entertainment','Travel') GROUP BY category ORDER BY 2 DESC LIMIT 1", -1, &q, 0) == SQLITE_OK) {
        sqlite3_bind_text(q, 1, m, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(q) == SQLITE_ROW) fact(f, "{0} is your largest day-to-day category at {1}. Cutting it by 10% saves {2} a month.", "cmm", sqlite3_column_text(q, 0), (long long)sqlite3_column_int64(q, 1), (long long)sqlite3_column_int64(q, 1) / 10);
    }
    if (q) sqlite3_finalize(q);
    if (f->n == before) fact(f, "Nothing stands out: no category is above its average or over budget.", "");
}
/* Payments that repeat every month at about the same amount: seen in three or more months, about once a month, the largest at
   most a quarter above the smallest, and still paid in the last two months. */
static void ask_recurring(Facts *f, const char *m) {
    char from[8], recent[8];
    long long total = 0;
    int n = 0;
    month_add(m, -11, from);
    month_add(m, -1, recent);
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(db, "SELECT description,COUNT(DISTINCT substr(date,1,7)) k,SUM(amount_minor)/COUNT(*) a FROM ask_tx WHERE type='expense' AND substr(date,1,7) BETWEEN ? AND ? GROUP BY lower(description) HAVING k>=3 AND COUNT(*)<=k+k/3 AND MAX(amount_minor)*4<=MIN(amount_minor)*5 AND MAX(substr(date,1,7))>=? ORDER BY a DESC", -1, &q, 0) == SQLITE_OK) {
        sqlite3_bind_text(q, 1, from, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 2, m, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 3, recent, -1, SQLITE_TRANSIENT);
        while (sqlite3_step(q) == SQLITE_ROW) {
            long long a = sqlite3_column_int64(q, 2);
            if (++n <= 12) fact(f, "{0}: about {1} a month, paid in {2} months.", "smn", sqlite3_column_text(q, 0), a, sqlite3_column_int(q, 1));
            total += a;
        }
    }
    if (q) sqlite3_finalize(q);
    if (!n) {
        fact(f, "No payment repeats every month at about the same amount.", "");
        return;
    }
    fact(f, "Together: about {0} a month, or {1} a year.", "mm", total, total * 12);
    fact(f, "Check whether you still use each of them.", "");
}
static int explain(Facts *f, const char *question) {
    SBuf u = {0}, p = {0};
    sb_add(&u, question);
    sb_add(&u, "\n\nFacts calculated by the app (all amounts are exact):\n");
    sb_add(&u, f->plain.p ? f->plain.p : "");
    sb_add(&p, "{\"messages\":[{\"role\":\"system\",\"content\":\"You explain a person's own spending in plain, friendly English. Use only the facts given. Copy amounts exactly as written and never calculate new ones. Do not give investment, tax or legal advice. Answer in at most 120 words, without headings. /no_think\"},{\"role\":\"user\",\"content\":");
    sb_json(&p, u.p);
    sb_add(&p, "}],\"temperature\":0.2,\"max_tokens\":320,\"stream\":false,\"chat_template_kwargs\":{\"enable_thinking\":false}}");
    int ok = !u.failed && !p.failed && start_ai_job(p.p, 4);
    sb_free(&u);
    sb_free(&p);
    return ok;
}
int ask_api(const char *path, const char *method, const char *body) {
    if (strcmp(path, "/api/ask") || strcmp(method, "POST")) return 0;
    char what[16], m[16], ex[8], day[16], prev[8];
    field(body, "question", what, sizeof what);
    field(body, "month", m, sizeof m);
    field(body, "explain", ex, sizeof ex);
    snprintf(day, sizeof day, "%.7s-01", m);
    if (strlen(m) != 7 || !valid_date(day)) {
        error("Choose a month.");
        return 1;
    }
    const char *q = !strcmp(what, "save") ? "Help me save more." : !strcmp(what, "top")     ? "Which category has the most spending?"
                                                               : !strcmp(what, "compare")   ? "Compare this month with the previous month."
                                                               : !strcmp(what, "recurring") ? "Which payments repeat every month?"
                                                                                            : NULL;
    if (!q) {
        error("Choose one of the suggested questions.");
        return 1;
    }
    /* The questions read this view: the whole ledger or one account. The id is a number, never text from the request. */
    char acct[24], view[600];
    field(body, "account_id", acct, sizeof acct);
    long long account = atoll(acct);
    execsql("DROP VIEW IF EXISTS temp.ask_tx");
    if (account > 0) snprintf(view, sizeof view, "CREATE TEMP VIEW ask_tx AS SELECT t.* FROM main.transactions t WHERE %s=%lld", TX_ACCOUNT, account);
    else snprintf(view, sizeof view, "CREATE TEMP VIEW ask_tx AS SELECT * FROM main.transactions");
    if (!execsql(view)) {
        error("Could not read the ledger.");
        return 1;
    }
    if (!sum_of("SELECT COUNT(*) FROM ask_tx WHERE type IN ('expense','income') AND substr(date,1,7)=?", m, NULL, NULL)) {
        error("There are no transactions in this month.");
        return 1;
    }
    Facts f;
    memset(&f, 0, sizeof f);
    prefs_get("currency", f.cur, sizeof f.cur);
    month_add(m, -1, prev);
    if (!strcmp(what, "top")) ask_top(&f, m, prev);
    else if (!strcmp(what, "compare")) ask_compare(&f, m, prev);
    else if (!strcmp(what, "recurring")) ask_recurring(&f, m);
    else ask_save(&f, m);
    int explaining = (!strcmp(ex, "1") || !strcmp(ex, "true")) && explain(&f, q);
    SBuf out = {0};
    sb_add(&out, "{\"ok\":true,\"facts\":[");
    sb_add(&out, f.json.p);
    sb_add(&out, "],\"plain\":");
    sb_json(&out, f.plain.p);
    sb_addf(&out, ",\"explaining\":%s}", explaining ? "true" : "false");
    int bad = out.failed || f.json.failed || f.plain.failed;
    sb_free(&f.json);
    sb_free(&f.plain);
    if (bad) {
        sb_free(&out);
        error("Not enough memory.");
        return 1;
    }
    resp_take(&out, "application/json");
    return 1;
}
