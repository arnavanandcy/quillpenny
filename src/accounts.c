/* Bank accounts: balances, minimum balances and which transactions belong to which account.

   A balance is never guessed from transactions. It is the closing balance of the newest imported statement, or a number
   the user typed in, and it always carries its date. */
#include "app.h"

int accounts_init(sqlite3 *c) {
    return sqlite3_exec(c, "CREATE TABLE IF NOT EXISTS accounts(id INTEGER PRIMARY KEY,name TEXT NOT NULL,bank TEXT NOT NULL DEFAULT '',balance_minor INTEGER NOT NULL DEFAULT 0,balance_date TEXT NOT NULL DEFAULT '',min_balance_minor INTEGER NOT NULL DEFAULT 0,rate_bp INTEGER NOT NULL DEFAULT 0,fee_minor INTEGER NOT NULL DEFAULT 0)", NULL, NULL, NULL) == SQLITE_OK;
}
/* "3.25" percent -> 325 basis points; up to two decimals, 0 to 100 */
static int rate_of(const char *s, int *ok) {
    long long v = money_minor(*s ? s : "0", ok);
    if (v < 0 || v > 10000) *ok = 0;
    return (int)v;
}
/* One year of simple interest, rounded down. */
static long long yearly(long long balance, int bp) { return balance > 0 ? balance / 10000 * bp + balance % 10000 * bp / 10000 : 0; }

static void list(void) {
    SBuf b = {0};
    sqlite3_stmt *q = NULL;
    int n = 0, best = 0;
    long long total = 0, interest = 0, locked = 0, fees = 0, better = 0;
    best = uni_scalar(db, "SELECT COALESCE(MAX(rate_bp),0) FROM accounts");
    sb_add(&b, "{\"accounts\":[");
    if (sqlite3_prepare_v2(db, "SELECT a.id,a.name,a.bank,a.balance_minor,a.balance_date,a.min_balance_minor,a.rate_bp,a.fee_minor,(SELECT COUNT(*) FROM transactions t WHERE " TX_ACCOUNT "=a.id) FROM accounts a ORDER BY a.name COLLATE NOCASE,a.id", -1, &q, 0) == SQLITE_OK)
        while (sqlite3_step(q) == SQLITE_ROW) {
            long long bal = sqlite3_column_int64(q, 3), min = sqlite3_column_int64(q, 5), fee = sqlite3_column_int64(q, 7);
            int bp = sqlite3_column_int(q, 6);
            sb_addf(&b, "%s{\"id\":%lld,\"name\":", n++ ? "," : "", (long long)sqlite3_column_int64(q, 0));
            sb_json(&b, (const char *)sqlite3_column_text(q, 1));
            sb_add(&b, ",\"bank\":");
            sb_json(&b, (const char *)sqlite3_column_text(q, 2));
            sb_add(&b, ",\"balance_date\":");
            sb_json(&b, (const char *)sqlite3_column_text(q, 4));
            /* what the money that must stay in this account would earn more at the user's own best rate */
            long long cost = yearly(min, best) - yearly(min, bp);
            sb_addf(&b, ",\"balance\":%lld,\"min_balance\":%lld,\"rate_bp\":%d,\"fee\":%lld,\"transactions\":%d,\"interest\":%lld,\"locked_cost\":%lld,\"below_min\":%s}",
                    bal, min, bp, fee, sqlite3_column_int(q, 8), yearly(bal, bp), cost, bal < min ? "true" : "false");
            total += bal;
            interest += yearly(bal, bp);
            locked += min;
            fees += fee;
            better += cost;
        }
    if (q) sqlite3_finalize(q);
    sb_addf(&b, "],\"total\":%lld,\"interest\":%lld,\"locked\":%lld,\"fees\":%lld,\"locked_cost\":%lld,\"best_rate_bp\":%d}", total, interest, locked, fees, better, best);
    if (b.failed) {
        sb_free(&b);
        error("Not enough memory.");
        return;
    }
    resp_take(&b, "application/json");
}
static void save(const char *body) {
    char id[24], name[200], bank[200], bal[40], min[40], rate[24], fee[40], date[16];
    int ok1, ok2, ok3, ok4;
    field(body, "id", id, sizeof id);
    field(body, "name", name, sizeof name);
    field(body, "bank", bank, sizeof bank);
    field(body, "balance", bal, sizeof bal);
    field(body, "min_balance", min, sizeof min);
    field(body, "rate", rate, sizeof rate);
    field(body, "fee", fee, sizeof fee);
    field(body, "balance_date", date, sizeof date);
    if (!*name || strlen(name) > 80 || strlen(bank) > 80) {
        error("Enter an account name of 1 to 80 characters.");
        return;
    }
    long long b = money_minor(*bal ? bal : "0", &ok1), m = money_minor(*min ? min : "0", &ok2), f = money_minor(*fee ? fee : "0", &ok3);
    int r = rate_of(rate, &ok4);
    if (!ok1 || !ok2 || !ok3 || m < 0 || f < 0) {
        error("Check the amounts: numbers with up to two decimal places.");
        return;
    }
    if (!ok4) {
        error("The interest rate must be between 0 and 100 percent.");
        return;
    }
    if (*date && !valid_date(date)) {
        error("Enter a valid date in YYYY-MM-DD format.");
        return;
    }
    sqlite3_stmt *q = NULL;
    long long n = atoll(id);
    int rc = sqlite3_prepare_v2(db, n > 0 ? "UPDATE accounts SET name=?,bank=?,balance_minor=?,balance_date=?,min_balance_minor=?,rate_bp=?,fee_minor=? WHERE id=?" : "INSERT INTO accounts(name,bank,balance_minor,balance_date,min_balance_minor,rate_bp,fee_minor) VALUES(?,?,?,?,?,?,?)", -1, &q, 0);
    if (rc == SQLITE_OK) {
        sqlite3_bind_text(q, 1, name, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 2, bank, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(q, 3, b);
        sqlite3_bind_text(q, 4, date, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(q, 5, m);
        sqlite3_bind_int(q, 6, r);
        sqlite3_bind_int64(q, 7, f);
        if (n > 0) sqlite3_bind_int64(q, 8, n);
        rc = sqlite3_step(q);
    }
    int changed = sqlite3_changes(db);
    if (q) sqlite3_finalize(q);
    if (rc != SQLITE_DONE || !changed) error("Could not save the account.");
    else ok();
}
/* Deleting an account keeps its transactions; they simply no longer belong to an account. */
static void drop(long long id) {
    char sql[300];
    snprintf(sql, sizeof sql, "BEGIN IMMEDIATE;UPDATE transactions SET account_id=NULL WHERE account_id=%lld;UPDATE import_batches SET account_id=NULL WHERE account_id=%lld;DELETE FROM accounts WHERE id=%lld;COMMIT", id, id, id);
    if (id <= 0 || !execsql(sql)) {
        if (id > 0) execsql("ROLLBACK");
        error("Could not delete the account.");
        return;
    }
    ok();
}
void accounts_statement(sqlite3 *c, long long account, long long batch, const URow *rows, int n, const UReport *rep) {
    char sql[200], date[11] = "", *err = NULL;
    if (account <= 0) return;
    snprintf(sql, sizeof sql, "UPDATE import_batches SET account_id=%lld WHERE id=%lld", account, batch);
    if (sqlite3_exec(c, sql, NULL, NULL, &err) != SQLITE_OK) sqlite3_free(err);
    for (int i = 0; i < n; i++)
        if (rows[i].valid && strcmp(rows[i].date, date) > 0) memcpy(date, rows[i].date, sizeof date);
    long long v = rep->closing;
    int have = rep->has_close;
    if (!have && rep->chain_usable) { /* no closing balance in the header: the running balance of the newest row */
        for (int i = 0; i < n; i++) {
            const URow *r = &rows[rep->reverse_order ? i : n - 1 - i];
            if (!r->valid || !r->balance_valid) continue;
            v = r->balance;
            have = 1;
            break;
        }
    }
    if (!have || !date[0] || !strcmp(rep->status, "mismatch")) return;
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(c, "UPDATE accounts SET balance_minor=?,balance_date=? WHERE id=? AND balance_date<=?", -1, &q, 0) != SQLITE_OK) return;
    sqlite3_bind_int64(q, 1, v);
    sqlite3_bind_text(q, 2, date, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(q, 3, account);
    sqlite3_bind_text(q, 4, date, -1, SQLITE_TRANSIENT);
    sqlite3_step(q);
    sqlite3_finalize(q);
}
int accounts_api(const char *path, const char *method, const char *body) {
    if (!strcmp(path, "/api/accounts") && !strcmp(method, "GET")) list();
    else if (!strcmp(path, "/api/accounts") && !strcmp(method, "POST")) save(body);
    else if (!strncmp(path, "/api/accounts/", 14) && !strcmp(method, "DELETE")) drop(atoll(path + 14));
    else return 0;
    return 1;
}
