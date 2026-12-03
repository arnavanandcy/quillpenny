/* Google Pay and FamX statement readers (V7.5 adapters) */
#include "app.h"

TLS char uni_self_name[96] = "";
/* Quillpenny V7.5: local deterministic statement parser and reversible import.
   Included by main.c after its database/JSON helpers. No network dependencies. */
#include <limits.h>
TLS GPRow gp_rows[GP_MAX];
TLS int gp_count, gp_unmatched, gp_topups;
TLS long long gp_sent, gp_received;
static int gp_month(const char *s) {
    const char *m[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    for (int i = 0; i < 12; i++)
        if (!strncmp(s, m[i], 3)) return i + 1;
    return 0;
}
int gp_has(const char *s, const char *term) {
    char a[600], b[100];
    size_t n = strlen(s);
    if (n >= sizeof a) n = sizeof a - 1;
    for (size_t i = 0; i < n; i++) a[i] = (char)tolower((unsigned char)s[i]);
    a[n] = 0;
    n = strlen(term);
    if (n >= sizeof b) n = sizeof b - 1;
    for (size_t i = 0; i < n; i++) b[i] = (char)tolower((unsigned char)term[i]);
    b[n] = 0;
    return strstr(a, b) != NULL;
}
static void gp_classify(GPRow *r) {
    r->auto_ok = 0;
    strcpy(r->category, "Other");
    strcpy(r->reason, "Review counterparty and accounting type");
    if (gp_has(r->desc, "Top-up to UPI Lite")) {
        strcpy(r->kind, "transfer");
        strcpy(r->reason, "Internal UPI Lite top-up");
        r->auto_ok = 1;
        gp_topups++;
        return;
    }
    if (gp_has(r->desc, "Received from")) {
        strcpy(r->kind, "unknown");
        strcpy(r->reason, "Incoming payment: income or transfer unclear");
        return;
    }
    if (!gp_has(r->desc, "Paid to ") || strlen(r->desc) <= 8) {
        strcpy(r->kind, "unknown");
        strcpy(r->reason, "Missing or unknown payment recipient");
        return;
    }
    strcpy(r->kind, "expense");
    const char *food[] = {"blinkit", "swiggy", "zomato", "magicpin", "restaurant", "cafe", "coffee", "dominos", "mcdonald", "burger", "canteen", NULL};
    const char *travel[] = {"uber", "rapido", "ola ", "metro", "irctc", NULL};
    const char *bills[] = {"recharge", "electricity", "airtel", "jio ", NULL};
    const char *shopping[] = {"amazon", "flipkart", "myntra", NULL};
    const char *education[] = {"cbse", "university", "college fees", NULL};
    const char *entertain[] = {"netflix", "spotify", "cinema", NULL};
    const char *health[] = {"pharmacy", "medical store", "hospital", NULL};
    struct {
        const char *const *words;
        const char *category;
    } rules[] = {{food, "Food"}, {travel, "Travel"}, {bills, "Bills"}, {shopping, "Shopping"}, {education, "Education"}, {entertain, "Entertainment"}, {health, "Health"}};
    for (size_t i = 0; i < sizeof rules / sizeof rules[0]; i++)
        for (int j = 0; rules[i].words[j]; j++)
            if (gp_has(r->desc, rules[i].words[j])) {
                strcpy(r->category, rules[i].category);
                strcpy(r->reason, "Verified merchant keyword rule");
                r->auto_ok = 1;
                return;
            }
    strcpy(r->kind, "unknown");
    strcpy(r->reason, "Unrecognized payee: possible peer transfer");
}
int gp_parse(const char *text) {
    gp_count = gp_unmatched = gp_topups = 0;
    gp_sent = gp_received = 0;
    int page = 1;
    char line[2048];
    GPRow cur = {0};
    int active = 0, has_id = 0;
    const char *p = text;
    while (*p) {
        size_t n = 0;
        while (p[n] && p[n] != '\n' && n < sizeof line - 1) n++;
        memcpy(line, p, n);
        line[n] = 0;
        p += n;
        if (*p == '\n') p++;
        if (n && line[n - 1] == '\r') line[n - 1] = 0;
        char *pg = strstr(line, "Page ");
        int pn = 0, pt = 0;
        if (pg && sscanf(pg, "Page %d of %d", &pn, &pt) == 2 && pn > 0 && pt >= pn) page = pn;
        char *id = strstr(line, "UPI Transaction ID:");
        if (id) {
            if (active) {
                char raw[100] = {0};
                sscanf(id + 19, " %99s", raw);
                size_t z = 0;
                for (size_t k = 0; raw[k] && z < sizeof cur.upi - 1; k++)
                    if (isdigit((unsigned char)raw[k])) cur.upi[z++] = raw[k];
                cur.upi[z] = 0;
                has_id = z >= 8;
            }
            continue;
        }
        int day = 0, year = 0;
        char mon[8] = {0};
        if (sscanf(line, " %2d %7[^,], %4d", &day, mon, &year) == 3 && gp_month(mon)) {
            /* Finalize the previous record before starting the next. */
            if (active) {
                cur.valid = has_id && valid_date(cur.date) && cur.paise > 0;
                if (!cur.valid) gp_unmatched++;
                gp_classify(&cur);
                if (cur.valid) {
                    if (gp_has(cur.desc, "Received from")) gp_received += cur.paise;
                    else if (!gp_has(cur.desc, "Top-up to UPI Lite")) gp_sent += cur.paise;
                }
                if (gp_count < GP_MAX) gp_rows[gp_count++] = cur;
                else return -1;
            }
            memset(&cur, 0, sizeof cur);
            active = 0;
            has_id = 0;
            int month = gp_month(mon);
            snprintf(cur.date, sizeof cur.date, "%04d-%02d-%02d", year, month, day);
            char *description = strstr(line, "Paid to ");
            if (!description) description = strstr(line, "Received from ");
            if (!description) description = strstr(line, "Top-up to UPI Lite");
            if (!description) continue;
            char *rupee = strstr(description, "\xe2\x82\xb9");
            if (!rupee) continue;
            size_t dlen = (size_t)(rupee - description);
            while (dlen && isspace((unsigned char)description[dlen - 1])) dlen--;
            if (dlen >= sizeof cur.desc) dlen = sizeof cur.desc - 1;
            memcpy(cur.desc, description, dlen);
            cur.desc[dlen] = 0;
            int good = 0;
            cur.paise = money_minor(rupee + 3, &good);
            if (!good) continue;
            cur.page = page;
            active = 1;
        }
    }
    if (active) {
        cur.valid = has_id && valid_date(cur.date) && cur.paise > 0;
        if (!cur.valid) gp_unmatched++;
        gp_classify(&cur);
        if (cur.valid) {
            if (gp_has(cur.desc, "Received from")) gp_received += cur.paise;
            else if (!gp_has(cur.desc, "Top-up to UPI Lite")) gp_sent += cur.paise;
        }
        if (gp_count < GP_MAX) gp_rows[gp_count++] = cur;
        else return -1;
    }
    return gp_count;
}
int gp_header_totals(const char *text, long long *sent, long long *received) {
    const char *hdr = strstr(text, "Transaction statement period");
    if (!hdr) return 0;
    const char *a = strstr(hdr, "\xe2\x82\xb9");
    if (!a || a - hdr > 650) return 0;
    const char *b = strstr(a + 3, "\xe2\x82\xb9");
    if (!b || b - a > 120) return 0;
    char sa[64] = {0}, sb[64] = {0};
    int i = 0;
    for (const char *p = a + 3; *p && (isdigit((unsigned char)*p) || *p == ',' || *p == '.') && i < 63; p++) sa[i++] = *p;
    i = 0;
    for (const char *p = b + 3; *p && (isdigit((unsigned char)*p) || *p == ',' || *p == '.') && i < 63; p++) sb[i++] = *p;
    int ok1 = 0, ok2 = 0;
    *sent = money_minor(sa, &ok1);
    *received = money_minor(sb, &ok2);
    return ok1 && ok2;
}
static int gp_init(void) { return execsql("CREATE TABLE IF NOT EXISTS import_batches(id INTEGER PRIMARY KEY,source TEXT NOT NULL,created_at TEXT DEFAULT CURRENT_TIMESTAMP,imported INTEGER NOT NULL DEFAULT 0,pending INTEGER NOT NULL DEFAULT 0,duplicates INTEGER NOT NULL DEFAULT 0);CREATE TABLE IF NOT EXISTS import_links(transaction_id INTEGER UNIQUE NOT NULL REFERENCES transactions(id) ON DELETE CASCADE,batch_id INTEGER NOT NULL REFERENCES import_batches(id),provider TEXT NOT NULL,external_id TEXT NOT NULL,original_date TEXT NOT NULL,original_amount INTEGER NOT NULL,original_description TEXT NOT NULL,original_type TEXT NOT NULL,original_category TEXT NOT NULL,UNIQUE(provider,external_id));CREATE TABLE IF NOT EXISTS import_exceptions(id INTEGER PRIMARY KEY,batch_id INTEGER NOT NULL REFERENCES import_batches(id),external_id TEXT NOT NULL,date TEXT NOT NULL,description TEXT NOT NULL,amount_minor INTEGER NOT NULL,kind TEXT NOT NULL,category TEXT NOT NULL,source_page INTEGER NOT NULL,reason TEXT NOT NULL,state TEXT NOT NULL DEFAULT 'pending',UNIQUE(external_id));"); }
int gp_v76_init(void) { return gp_init() && execsql("CREATE TABLE IF NOT EXISTS import_direction(transaction_id INTEGER PRIMARY KEY REFERENCES transactions(id) ON DELETE CASCADE,direction TEXT NOT NULL CHECK(direction IN ('incoming','outgoing')),origin TEXT NOT NULL DEFAULT 'google_pay');CREATE TABLE IF NOT EXISTS import_actions(id INTEGER PRIMARY KEY,batch_id INTEGER NOT NULL,action TEXT NOT NULL,affected INTEGER NOT NULL,created_at TEXT DEFAULT CURRENT_TIMESTAMP);"); }
/* V7.8: FamX table adapter.  The original C accounting and GPay parser remain intact.
   We use statement-specific row boundaries rather than asking a language model to
   reconstruct exact monetary amounts. */
TLS long long famx_balances[GP_MAX];
TLS int famx_balance_valid[GP_MAX];
int famx_parse(const char *text, long long *deposits, long long *withdrawals) {
    gp_count = gp_topups = gp_unmatched = 0;
    gp_sent = gp_received = 0;
    *deposits = *withdrawals = 0;
    memset(famx_balances, 0, sizeof famx_balances);
    memset(famx_balance_valid, 0, sizeof famx_balance_valid);
    int page = 1, active = 0;
    GPRow row = {0};
    long long current_balance = 0;
    int current_balance_valid = 0;
    const char *p = text;
    char line[2048];
    while (*p) {
        size_t n = 0;
        while (p[n] && p[n] != '\n' && n < sizeof(line) - 1) n++;
        memcpy(line, p, n);
        line[n] = 0;
        p += n;
        if (*p == '\n') p++;
        if (n && line[n - 1] == '\r') line[n - 1] = 0;
        int pg = 0, of = 0;
        if (sscanf(line, " Page %d of %d", &pg, &of) == 2 && pg > 0) page = pg;
        int day = 0, year = 0;
        char month[8] = {0};
        char *counterparty = strstr(line, "To ");
        int incoming = 0;
        if (!counterparty) {
            counterparty = strstr(line, "From ");
            incoming = counterparty != NULL;
        }
        if (counterparty && sscanf(line, " %d %7s %d", &day, month, &year) == 3 && gp_month(month)) {
            if (active) {
                row.valid = valid_date(row.date) && row.paise > 0 && strlen(row.upi) > 4;
                if (!row.valid) gp_unmatched++;
                if (gp_count >= GP_MAX) return -1;
                famx_balances[gp_count] = current_balance;
                famx_balance_valid[gp_count] = current_balance_valid;
                gp_rows[gp_count++] = row;
            }
            memset(&row, 0, sizeof row);
            active = 0;
            current_balance_valid = 0;
            int m = gp_month(month);
            snprintf(row.date, sizeof row.date, "%04d-%02d-%02d", year, m, day);
            char *a = strstr(counterparty, "\xe2\x82\xb9");
            if (!a) continue;
            size_t len = (size_t)(a - counterparty);
            while (len && isspace((unsigned char)counterparty[len - 1])) len--;
            if (len >= sizeof row.desc) len = sizeof row.desc - 1;
            memcpy(row.desc, counterparty, len);
            row.desc[len] = 0;
            char amount[80] = {0};
            size_t k = 0;
            for (char *z = a + 3; *z && (isdigit((unsigned char)*z) || *z == ',' || *z == '.') && k < sizeof amount - 1; z++) amount[k++] = *z;
            int ok = 0;
            row.paise = money_minor(amount, &ok);
            if (!ok || row.paise <= 0) continue;
            /* Second rupee amount in each row is the closing balance after that transaction. */
            char *balance_mark = strstr(a + 3, "\xe2\x82\xb9");
            if (balance_mark) {
                char b[80] = {0};
                size_t j = 0;
                for (char *z = balance_mark + 3; *z && (isdigit((unsigned char)*z) || *z == ',' || *z == '.') && j < sizeof b - 1; z++) b[j++] = *z;
                current_balance = money_minor(b, &current_balance_valid);
            }
            row.page = page;
            strcpy(row.category, "Other");
            strcpy(row.kind, "unknown");
            strcpy(row.reason, incoming ? "Incoming funds: source needs accounting review" : "Outgoing payment: recipient needs accounting review");
            if (incoming) {
                *deposits += row.paise;
                gp_received += row.paise;
            } else {
                *withdrawals += row.paise;
                gp_sent += row.paise;
            }
            if (!incoming && gp_has(row.desc, "Boost Up Fee")) {
                strcpy(row.kind, "expense");
                strcpy(row.category, "Bills");
                strcpy(row.reason, "Explicitly named service fee");
                row.auto_ok = 1;
            }
            if (!incoming && uni_self_name[0] && gp_has(row.desc, uni_self_name)) {
                strcpy(row.kind, "transfer");
                strcpy(row.reason, "Possible self transfer; verify account ownership");
            }
            active = 1;
            continue;
        }
        if (active) {
            char *id = strstr(line, "Txn ID:");
            if (id) {
                id += 7;
                while (isspace((unsigned char)*id)) id++;
                size_t k = 0;
                while (id[k] && !isspace((unsigned char)id[k]) && k < sizeof(row.upi) - 7) k++;
                memcpy(row.upi, "famx:", 5);
                memcpy(row.upi + 5, id, k);
                row.upi[k + 5] = 0;
            }
        }
    }
    if (active) {
        row.valid = valid_date(row.date) && row.paise > 0 && strlen(row.upi) > 5;
        if (!row.valid) gp_unmatched++;
        if (gp_count >= GP_MAX) return -1;
        famx_balances[gp_count] = current_balance;
        famx_balance_valid[gp_count] = current_balance_valid;
        gp_rows[gp_count++] = row;
    }
    return gp_count;
}
int famx_header(const char *text, long long *deposit, long long *withdrawal, long long *opening, long long *closing) {
    const char *start = strstr(text, "Opening Balance");
    if (!start) return 0;
    const char *end = strstr(start, "Date & Time");
    if (!end || end - start > 1500) return 0;
    const char *r = start;
    long long values[4];
    int count = 0;
    while (r < end && count < 4) {
        const char *mark = strstr(r, "\xe2\x82\xb9");
        if (!mark || mark >= end) break;
        char amount[80] = {0};
        int j = 0;
        const char *z = mark + 3;
        while ((*z == '+' || *z == '-') && j < 79) amount[j++] = *z++;
        while ((isdigit((unsigned char)*z) || *z == ',' || *z == '.') && j < 79) amount[j++] = *z++;
        int ok = 0;
        long long v = money_minor(amount, &ok);
        if (ok) values[count++] = llabs(v);
        r = z;
    }
    if (count != 4) return 0;
    *opening = values[0];
    *deposit = values[1];
    *withdrawal = values[2];
    *closing = values[3];
    return 1;
}
void gp_import_api(const char *body) {
    char *text = malloc(650000);
    if (!text) {
        error("Insufficient memory.");
        return;
    }
    field(body, "text", text, 650000);
    char provider[24];
    field(body, "provider", provider, sizeof provider);
    int isfamx = !strcmp(provider, "famx");
    long long fdep = 0, fwith = 0;
    int count = isfamx ? famx_parse(text, &fdep, &fwith) : gp_parse(text);
    if (count <= 0) {
        free(text);
        error(count < 0 ? "Too many transactions in statement." : "No recognized statement transaction blocks found; nothing saved.");
        return;
    }
    long long header_sent = 0, header_received = 0;
    int header_ok = isfamx ? 0 : gp_header_totals(text, &header_sent, &header_received);
    if (isfamx) {
        long long opening = 0, closing = 0;
        header_ok = famx_header(text, &header_received, &header_sent, &opening, &closing);
        if (!header_ok || opening + header_received - header_sent != closing) {
            free(text);
            error("FamX statement header/balance reconciliation failed. No data saved.");
            return;
        }
        if (header_received != fdep || header_sent != fwith) {
            free(text);
            error("FamX transaction totals differ from statement header. No data saved.");
            return;
        }
        for (int i = 0; i < count; i++) {
            if (!famx_balance_valid[i]) {
                /* Some statements show '-' for a temporary authorization immediately reversed.
                   Require an adjacent matching reversal with equal amount and identical balance
                   before treating the pair as zero net change. Both records remain in review. */
                if (i > 0 && i + 1 < count && famx_balance_valid[i - 1] && famx_balance_valid[i + 1] &&
                    famx_balances[i - 1] == famx_balances[i + 1] && gp_rows[i - 1].paise == gp_rows[i].paise &&
                    gp_has(gp_rows[i - 1].desc, "From ") && gp_has(gp_rows[i].desc, "To ")) {
                    gp_rows[i - 1].auto_ok = 0;
                    gp_rows[i].auto_ok = 0;
                    strcpy(gp_rows[i - 1].reason, "Reversal pair: review authorization");
                    strcpy(gp_rows[i].reason, "Reversal pair: no running balance");
                    continue;
                }
                free(text);
                error("FamX missing transaction balance without matching reversal. No data saved.");
                return;
            }
            if (i + 1 < count && !famx_balance_valid[i + 1] && i + 2 < count && famx_balance_valid[i + 2] &&
                gp_rows[i].paise == gp_rows[i + 1].paise && gp_has(gp_rows[i].desc, "From ") && gp_has(gp_rows[i + 1].desc, "To ") && famx_balances[i] == famx_balances[i + 2]) continue;
            long long previous = (i + 1 < count) ? famx_balances[i + 1] : opening;
            long long delta = gp_has(gp_rows[i].desc, "From ") ? gp_rows[i].paise : -gp_rows[i].paise;
            if (previous + delta != famx_balances[i]) {
                free(text);
                error("FamX running balance sequence does not reconcile. No records saved.");
                return;
            }
        }
        if (famx_balances[0] != closing) {
            free(text);
            error("FamX latest closing balance differs from statement header.");
            return;
        }
    }
    /* Header totals exclude UPI Lite top-ups and must match extracted gross directions. */
    if (header_ok && (header_sent != gp_sent || header_received != gp_received)) {
        free(text);
        error("Statement totals do not reconcile with extracted transactions. No automatic import was performed.");
        return;
    }
    free(text);
    if (!gp_init()) {
        error("Could not prepare import tables.");
        return;
    }
    if (!execsql("BEGIN IMMEDIATE")) {
        error("Database is busy; no changes made.");
        return;
    }
    sqlite3_stmt *batch = NULL, *lookup = NULL, *ins = NULL, *link = NULL, *pending = NULL;
    int fail = 0, inserted = 0, held = 0, duplicates = 0, invalid = 0;
    if (sqlite3_prepare_v2(db, "INSERT INTO import_batches(source) VALUES(?)", -1, &batch, 0) != SQLITE_OK || (sqlite3_bind_text(batch, 1, isfamx ? "famx" : "google_pay", -1, SQLITE_STATIC), sqlite3_step(batch) != SQLITE_DONE)) fail = 1;
    if (batch) sqlite3_finalize(batch);
    long long batchid = 0;
    if (!fail) {
        sqlite3_stmt *q = NULL;
        if (sqlite3_prepare_v2(db, "SELECT last_insert_rowid()", -1, &q, 0) == SQLITE_OK && sqlite3_step(q) == SQLITE_ROW) batchid = sqlite3_column_int64(q, 0);
        if (q) sqlite3_finalize(q);
        if (!batchid) fail = 1;
    }
    if (!fail && (sqlite3_prepare_v2(db, "SELECT 1 FROM import_links WHERE external_id=? UNION SELECT 1 FROM import_exceptions WHERE external_id=? LIMIT 1", -1, &lookup, 0) != SQLITE_OK || sqlite3_prepare_v2(db, "INSERT INTO transactions(date,description,type,amount_minor,category,notes,source) VALUES(?,?,?,?,?,'Imported statement','pdf')", -1, &ins, 0) != SQLITE_OK || sqlite3_prepare_v2(db, "INSERT INTO import_links(transaction_id,batch_id,provider,external_id,original_date,original_amount,original_description,original_type,original_category) VALUES(?,?,?, ?,?,?,?,?,?)", -1, &link, 0) != SQLITE_OK || sqlite3_prepare_v2(db, "INSERT INTO import_exceptions(batch_id,external_id,date,description,amount_minor,kind,category,source_page,reason) VALUES(?,?,?,?,?,?,?,?,?)", -1, &pending, 0) != SQLITE_OK)) fail = 1;
    for (int i = 0; !fail && i < count; i++) {
        GPRow *r = &gp_rows[i];
        if (!r->valid) {
            invalid++;
            continue;
        }
        sqlite3_reset(lookup);
        sqlite3_clear_bindings(lookup);
        sqlite3_bind_text(lookup, 1, r->upi, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(lookup, 2, r->upi, -1, SQLITE_TRANSIENT);
        int exists = sqlite3_step(lookup);
        if (exists == SQLITE_ROW) {
            duplicates++;
            continue;
        }
        if (exists != SQLITE_DONE) {
            fail = 1;
            break;
        }
        if (r->auto_ok) {
            sqlite3_reset(ins);
            sqlite3_clear_bindings(ins);
            sqlite3_bind_text(ins, 1, r->date, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(ins, 2, r->desc, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(ins, 3, r->kind, -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(ins, 4, r->paise);
            sqlite3_bind_text(ins, 5, r->category, -1, SQLITE_TRANSIENT);
            if (sqlite3_step(ins) != SQLITE_DONE) {
                fail = 1;
                break;
            }
            sqlite3_stmt *q = NULL;
            long long txid = 0;
            if (sqlite3_prepare_v2(db, "SELECT last_insert_rowid()", -1, &q, 0) == SQLITE_OK && sqlite3_step(q) == SQLITE_ROW) txid = sqlite3_column_int64(q, 0);
            if (q) sqlite3_finalize(q);
            sqlite3_reset(link);
            sqlite3_clear_bindings(link);
            sqlite3_bind_int64(link, 1, txid);
            sqlite3_bind_int64(link, 2, batchid);
            sqlite3_bind_text(link, 3, isfamx ? "famx" : "google_pay", -1, SQLITE_STATIC);
            sqlite3_bind_text(link, 4, r->upi, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(link, 5, r->date, -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(link, 6, r->paise);
            sqlite3_bind_text(link, 7, r->desc, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(link, 8, r->kind, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(link, 9, r->category, -1, SQLITE_TRANSIENT);
            if (sqlite3_step(link) != SQLITE_DONE) {
                fail = 1;
                break;
            }
            inserted++;
        } else {
            sqlite3_reset(pending);
            sqlite3_clear_bindings(pending);
            sqlite3_bind_int64(pending, 1, batchid);
            sqlite3_bind_text(pending, 2, r->upi, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(pending, 3, r->date, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(pending, 4, r->desc, -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(pending, 5, r->paise);
            sqlite3_bind_text(pending, 6, r->kind, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(pending, 7, r->category, -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(pending, 8, r->page);
            sqlite3_bind_text(pending, 9, r->reason, -1, SQLITE_TRANSIENT);
            if (sqlite3_step(pending) != SQLITE_DONE) {
                fail = 1;
                break;
            }
            held++;
        }
    }
    if (lookup) sqlite3_finalize(lookup);
    if (ins) sqlite3_finalize(ins);
    if (link) sqlite3_finalize(link);
    if (pending) sqlite3_finalize(pending);
    if (!fail) {
        sqlite3_stmt *u = NULL;
        if (sqlite3_prepare_v2(db, "UPDATE import_batches SET imported=?,pending=?,duplicates=? WHERE id=?", -1, &u, 0) != SQLITE_OK) fail = 1;
        else {
            sqlite3_bind_int64(u, 1, inserted);
            sqlite3_bind_int64(u, 2, held);
            sqlite3_bind_int64(u, 3, duplicates);
            sqlite3_bind_int64(u, 4, batchid);
            if (sqlite3_step(u) != SQLITE_DONE) fail = 1;
        }
        if (u) sqlite3_finalize(u);
    }
    if (fail || !execsql("COMMIT")) {
        execsql("ROLLBACK");
        error("Statement import failed; database transaction rolled back.");
        return;
    }
    snprintf(response, sizeof response, "{\"ok\":true,\"batch_id\":%lld,\"detected\":%d,\"imported\":%d,\"pending\":%d,\"duplicates\":%d,\"invalid\":%d,\"topups\":%d,\"gross_sent_paise\":%lld,\"gross_received_paise\":%lld,\"header_reconciled\":%s}", batchid, count, inserted, held, duplicates, invalid, gp_topups, gp_sent, gp_received, header_ok ? "true" : "false");
    rp = strlen(response);
}
