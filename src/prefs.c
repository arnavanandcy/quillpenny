/* Preferences stored in the app_settings table. Every value is validated before it is saved. */
#include "app.h"
#include "prefs.h"

typedef struct {
    const char *key;
    const char *def;
} PrefDef;

static const PrefDef PREFS[] = {{"currency", "INR"}, {"locale", "en-IN"}, {"language", "en"}, {"theme", "dark"}, {"date_order", "auto"}, {"setup_done", "0"}};
#define NPREFS (sizeof PREFS / sizeof PREFS[0])

/* Currencies with two decimal places (money is stored in minor units of 1/100). */
static const char *const CURRENCIES[] = {"INR", "USD", "EUR", "GBP", "AUD", "CAD", "SGD", "AED", "CHF", "ZAR", "NZD", "CNY", "SEK", "NOK", "DKK", "PLN", "MXN", "BRL", "HKD", "THB"};

static int in_list(const char *v, const char *const *list, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (!strcmp(v, list[i])) return 1;
    return 0;
}

static int valid_pref(const char *key, const char *v) {
    static const char *const langs[] = {"en", "hi"};
    static const char *const themes[] = {"dark", "light", "auto"};
    static const char *const orders[] = {"auto", "dmy", "mdy"};
    static const char *const flags[] = {"0", "1"};
    if (!strcmp(key, "currency")) return in_list(v, CURRENCIES, sizeof CURRENCIES / sizeof *CURRENCIES);
    if (!strcmp(key, "language")) return in_list(v, langs, 2);
    if (!strcmp(key, "theme")) return in_list(v, themes, 3);
    if (!strcmp(key, "date_order")) return in_list(v, orders, 3);
    if (!strcmp(key, "setup_done")) return in_list(v, flags, 2);
    if (!strcmp(key, "locale")) {
        size_t n = strlen(v);
        if (n < 2 || n > 15) return 0;
        for (size_t i = 0; i < n; i++)
            if (!isalnum((unsigned char)v[i]) && v[i] != '-') return 0;
        return 1;
    }
    return 0;
}

void prefs_get(const char *key, char *out, size_t cap) {
    const char *def = "";
    for (size_t i = 0; i < NPREFS; i++)
        if (!strcmp(PREFS[i].key, key)) def = PREFS[i].def;
    snprintf(out, cap, "%s", def);
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(db, "SELECT value FROM app_settings WHERE key=?", -1, &q, 0) != SQLITE_OK) return;
    sqlite3_bind_text(q, 1, key, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(q) == SQLITE_ROW) snprintf(out, cap, "%s", (const char *)sqlite3_column_text(q, 0));
    sqlite3_finalize(q);
}

int prefs_api(const char *path, const char *method, const char *body) {
    if (strcmp(path, "/api/prefs")) return 0;
    char v[64];
    if (!strcmp(method, "POST")) {
        char vals[NPREFS][64];
        int have[NPREFS] = {0};
        for (size_t i = 0; i < NPREFS; i++) {
            field(body, PREFS[i].key, v, sizeof v);
            if (!*v) continue;
            if (!valid_pref(PREFS[i].key, v)) {
                char m[96];
                snprintf(m, sizeof m, "Unsupported value for %s.", PREFS[i].key);
                error(m);
                return 1;
            }
            snprintf(vals[i], sizeof vals[i], "%s", v);
            have[i] = 1;
        }
        for (size_t i = 0; i < NPREFS; i++) {
            if (!have[i]) continue;
            sqlite3_stmt *q = NULL;
            sqlite3_prepare_v2(db, "INSERT INTO app_settings(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value", -1, &q, 0);
            sqlite3_bind_text(q, 1, PREFS[i].key, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(q, 2, vals[i], -1, SQLITE_TRANSIENT);
            int rc = sqlite3_step(q);
            sqlite3_finalize(q);
            if (rc != SQLITE_DONE) {
                error("Could not save preferences.");
                return 1;
            }
        }
        /* keep the legacy profile.currency column in step */
        if (have[0]) {
            sqlite3_stmt *q = NULL;
            sqlite3_prepare_v2(db, "UPDATE profile SET currency=? WHERE id=1", -1, &q, 0);
            sqlite3_bind_text(q, 1, vals[0], -1, SQLITE_TRANSIENT);
            sqlite3_step(q);
            sqlite3_finalize(q);
        }
    } else if (strcmp(method, "GET")) {
        error("Method not allowed.");
        return 1;
    }
    add("{");
    for (size_t i = 0; i < NPREFS; i++) {
        char val[64], buf[160];
        prefs_get(PREFS[i].key, val, sizeof val);
        snprintf(buf, sizeof buf, "%s\"%s\":\"%s\"", i ? "," : "", PREFS[i].key, val);
        add(buf);
    }
    add(",\"ocr\":");
    add(ocr_available() ? "true}" : "false}");
    return 1;
}
