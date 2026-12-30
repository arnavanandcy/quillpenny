/* Data portability: CSV, JSON and Excel export; database backup and restore.
   Everything is written from SQLite by this process; nothing leaves the computer. */
#include "app.h"

static const char TX_SQL[] = "SELECT date,description,amount_minor,type,category,notes,source FROM transactions ORDER BY date,id";

static void sb_money(SBuf *b, long long v) { sb_addf(b, "%s%lld.%02lld", v < 0 ? "-" : "", llabs(v) / 100, llabs(v) % 100); }
static const char *col(sqlite3_stmt *q, int i) {
    const char *s = (const char *)sqlite3_column_text(q, i);
    return s ? s : "";
}

/* ---------------------------------------------------------------------- CSV */
/* A description such as "=HYPERLINK(...)" must stay text when the file is opened in a spreadsheet. */
static void csv_cell(SBuf *b, const char *s) {
    sb_add(b, "\"");
    if (*s && strchr("=+-@\t\r", *s)) sb_add(b, "'");
    for (; *s; s++) {
        if (*s == '"') sb_add(b, "\"");
        sb_addn(b, s, 1);
    }
    sb_add(b, "\"");
}
static void export_csv(SBuf *b) {
    sqlite3_stmt *q = NULL;
    sb_add(b, "\xef\xbb\xbf"
              "Date,Description,Amount,Type,Category,Notes\r\n"); /* the Import page reads the same columns back */
    if (sqlite3_prepare_v2(db, TX_SQL, -1, &q, 0) != SQLITE_OK) return;
    while (sqlite3_step(q) == SQLITE_ROW) {
        sb_add(b, col(q, 0));
        sb_add(b, ",");
        csv_cell(b, col(q, 1));
        sb_add(b, ",");
        sb_money(b, sqlite3_column_int64(q, 2));
        sb_add(b, ",");
        sb_add(b, col(q, 3));
        sb_add(b, ",");
        csv_cell(b, col(q, 4));
        sb_add(b, ",");
        csv_cell(b, col(q, 5));
        sb_add(b, "\r\n");
    }
    sqlite3_finalize(q);
}

/* --------------------------------------------------------------------- JSON */
static void json_table(SBuf *b, const char *name, const char *sql, const char *const *keys, int money) {
    sqlite3_stmt *q = NULL;
    int n = 0;
    sb_addf(b, ",\n\"%s\":[", name);
    if (sqlite3_prepare_v2(db, sql, -1, &q, 0) == SQLITE_OK)
        while (sqlite3_step(q) == SQLITE_ROW) {
            sb_add(b, n++ ? ",\n{" : "\n{");
            for (int i = 0; keys[i]; i++) {
                sb_addf(b, "%s\"%s\":", i ? "," : "", keys[i]);
                if (i == money) sb_addf(b, "%lld", (long long)sqlite3_column_int64(q, i));
                else sb_json(b, col(q, i));
            }
            sb_add(b, "}");
        }
    if (q) sqlite3_finalize(q);
    sb_add(b, "]");
}
static void export_json(SBuf *b) {
    static const char *const tx[] = {"date", "description", "amount_minor", "type", "category", "notes", "source", NULL};
    static const char *const ac[] = {"name", "bank", "balance_minor", "balance_date", NULL};
    static const char *const bu[] = {"month", "category", "limit_minor", NULL};
    static const char *const ru[] = {"keyword", "category", NULL};
    char cur[16];
    prefs_get("currency", cur, sizeof cur);
    sb_addf(b, "{\"format\":\"quillpenny-export\",\"version\":1,\"app_version\":\"%s\",\"currency\":\"%s\",\"amounts\":\"minor units (1/100)\"", QP_VERSION, cur);
    json_table(b, "transactions", TX_SQL, tx, 2);
    json_table(b, "accounts", "SELECT name,bank,balance_minor,balance_date FROM accounts ORDER BY name,id", ac, 2);
    json_table(b, "budgets", "SELECT month,category,limit_minor FROM budgets ORDER BY month,category", bu, 2);
    json_table(b, "rules", "SELECT keyword,category FROM rules ORDER BY id", ru, -1);
    sb_add(b, "}\n");
}

/* --------------------------------------------------------------------- XLSX
   An .xlsx file is a ZIP archive of XML parts. The parts are stored uncompressed, so no library is needed. */
static uint32_t crc32_of(const char *p, size_t n) {
    uint32_t c = 0xffffffffU;
    for (size_t i = 0; i < n; i++) {
        c ^= (unsigned char)p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320U & (0U - (c & 1U)));
    }
    return ~c;
}
static void le(SBuf *b, unsigned long v, int bytes) {
    for (int i = 0; i < bytes; i++) {
        char c = (char)((v >> (8 * i)) & 255);
        sb_addn(b, &c, 1);
    }
}
typedef struct {
    SBuf out, dir;
    int count;
} Zip;
static void zip_add(Zip *z, const char *name, const SBuf *data) {
    uint32_t crc = crc32_of(data->p ? data->p : "", data->n);
    unsigned long at = (unsigned long)z->out.n;
    size_t nl = strlen(name);
    if (data->failed) z->out.failed = 1;
    for (int central = 0; central < 2; central++) {
        SBuf *b = central ? &z->dir : &z->out;
        sb_addn(b, central ? "PK\x01\x02" : "PK\x03\x04", 4);
        if (central) le(b, 20, 2);
        le(b, 20, 2);
        le(b, 0x0800, 2); /* names are UTF-8 */
        le(b, 0, 2);      /* stored */
        le(b, 0, 2);
        le(b, 0x5c21, 2); /* fixed date (2026-01-01): the same data gives the same file */
        le(b, crc, 4);
        le(b, (unsigned long)data->n, 4);
        le(b, (unsigned long)data->n, 4);
        le(b, (unsigned long)nl, 2);
        le(b, 0, 2);
        if (central) {
            le(b, 0, 2);
            le(b, 0, 2);
            le(b, 0, 2);
            le(b, 0, 4);
            le(b, at, 4);
        }
        sb_addn(b, name, nl);
        if (!central && data->n) sb_addn(b, data->p, data->n);
    }
    z->count++;
}
static void zip_text(Zip *z, const char *name, const char *text) {
    SBuf b = {0};
    sb_add(&b, text);
    zip_add(z, name, &b);
    sb_free(&b);
}
static void zip_end(Zip *z) {
    unsigned long at = (unsigned long)z->out.n;
    if (z->dir.p) sb_addn(&z->out, z->dir.p, z->dir.n);
    sb_addn(&z->out, "PK\x05\x06\0\0\0\0", 8);
    le(&z->out, (unsigned long)z->count, 2);
    le(&z->out, (unsigned long)z->count, 2);
    le(&z->out, (unsigned long)z->dir.n, 4);
    le(&z->out, at, 4);
    le(&z->out, 0, 2);
    sb_free(&z->dir);
}
static void xml_text(SBuf *b, const char *s) {
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '&') sb_add(b, "&amp;");
        else if (c == '<') sb_add(b, "&lt;");
        else if (c == '>') sb_add(b, "&gt;");
        else if (c >= 32 || c == '\t' || c == '\n') sb_addn(b, s, 1); /* other control characters are not allowed in XML */
    }
}
static void x_str(SBuf *b, const char *s, int style) {
    sb_addf(b, "<c s=\"%d\" t=\"inlineStr\"><is><t xml:space=\"preserve\">", style);
    xml_text(b, s);
    sb_add(b, "</t></is></c>");
}
static void x_money(SBuf *b, long long v) {
    sb_add(b, "<c s=\"3\"><v>");
    sb_money(b, v);
    sb_add(b, "</v></c>");
}
/* Excel day number (1899-12-30 = 0) of an ISO date */
static long excel_day(const char *iso) {
    int y = atoi(iso), m = atoi(iso + 5), d = atoi(iso + 8);
    if (m <= 2) {
        y--;
        m += 12;
    }
    return 365L * y + y / 4 - y / 100 + y / 400 + (153L * (m - 3) + 2) / 5 + d - 1 - 693899L;
}
static void sheet_open(SBuf *b, const char *cols, const char *const *head) {
    sb_add(b, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"><sheetViews><sheetView workbookViewId=\"0\"><pane ySplit=\"1\" topLeftCell=\"A2\" activePane=\"bottomLeft\" state=\"frozen\"/></sheetView></sheetViews><cols>");
    sb_add(b, cols);
    sb_add(b, "</cols><sheetData><row>");
    for (int i = 0; head[i]; i++) x_str(b, head[i], 1);
    sb_add(b, "</row>");
}
static void export_xlsx(SBuf *out) {
    static const char *const h1[] = {"Date", "Description", "Amount", "Type", "Category", "Notes", NULL};
    static const char *const h2[] = {"Month", "Income", "Expenses", "Refunds", "Net", NULL};
    Zip z;
    memset(&z, 0, sizeof z);
    zip_text(&z, "[Content_Types].xml", "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/xml\"/><Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/><Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/><Override PartName=\"/xl/worksheets/sheet2.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/><Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/></Types>");
    zip_text(&z, "_rels/.rels", "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/></Relationships>");
    zip_text(&z, "xl/workbook.xml", "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"><sheets><sheet name=\"Transactions\" sheetId=\"1\" r:id=\"rId1\"/><sheet name=\"By month\" sheetId=\"2\" r:id=\"rId2\"/></sheets></workbook>");
    zip_text(&z, "xl/_rels/workbook.xml.rels", "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet1.xml\"/><Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet2.xml\"/><Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/></Relationships>");
    zip_text(&z, "xl/styles.xml", "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"><numFmts count=\"1\"><numFmt numFmtId=\"164\" formatCode=\"yyyy\\-mm\\-dd\"/></numFmts><fonts count=\"2\"><font><sz val=\"11\"/><name val=\"Calibri\"/></font><font><b/><sz val=\"11\"/><name val=\"Calibri\"/></font></fonts><fills count=\"2\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill></fills><borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders><cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs><cellXfs count=\"4\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/><xf numFmtId=\"0\" fontId=\"1\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyFont=\"1\"/><xf numFmtId=\"164\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/><xf numFmtId=\"4\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/></cellXfs><cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles></styleSheet>");
    sqlite3_stmt *q = NULL;
    SBuf s = {0};
    int rows = 1;
    sheet_open(&s, "<col min=\"1\" max=\"1\" width=\"12\" customWidth=\"1\"/><col min=\"2\" max=\"2\" width=\"48\" customWidth=\"1\"/><col min=\"3\" max=\"5\" width=\"15\" customWidth=\"1\"/><col min=\"6\" max=\"6\" width=\"30\" customWidth=\"1\"/>", h1);
    if (sqlite3_prepare_v2(db, TX_SQL, -1, &q, 0) == SQLITE_OK)
        while (sqlite3_step(q) == SQLITE_ROW) {
            rows++;
            sb_addf(&s, "<row><c s=\"2\"><v>%ld</v></c>", excel_day(col(q, 0)));
            x_str(&s, col(q, 1), 0);
            x_money(&s, sqlite3_column_int64(q, 2));
            for (int i = 3; i < 6; i++) x_str(&s, col(q, i), 0);
            sb_add(&s, "</row>");
        }
    if (q) sqlite3_finalize(q);
    q = NULL;
    sb_addf(&s, "</sheetData><autoFilter ref=\"A1:F%d\"/></worksheet>", rows);
    zip_add(&z, "xl/worksheets/sheet1.xml", &s);
    sb_free(&s);
    sheet_open(&s, "<col min=\"1\" max=\"5\" width=\"15\" customWidth=\"1\"/>", h2);
    if (sqlite3_prepare_v2(db, "SELECT substr(date,1,7),SUM(CASE type WHEN 'income' THEN amount_minor ELSE 0 END),SUM(CASE type WHEN 'expense' THEN amount_minor ELSE 0 END),SUM(CASE type WHEN 'refund' THEN amount_minor ELSE 0 END) FROM transactions GROUP BY 1 ORDER BY 1", -1, &q, 0) == SQLITE_OK) {
        int r = 1;
        while (sqlite3_step(q) == SQLITE_ROW) {
            long long v[3];
            r++;
            sb_add(&s, "<row>");
            x_str(&s, col(q, 0), 0);
            for (int i = 0; i < 3; i++) {
                v[i] = sqlite3_column_int64(q, i + 1);
                x_money(&s, v[i]);
            }
            sb_addf(&s, "<c s=\"3\"><f>B%d-C%d+D%d</f><v>", r, r, r);
            sb_money(&s, v[0] - v[1] + v[2]);
            sb_add(&s, "</v></c></row>");
        }
    }
    if (q) sqlite3_finalize(q);
    sb_add(&s, "</sheetData></worksheet>");
    zip_add(&z, "xl/worksheets/sheet2.xml", &s);
    sb_free(&s);
    zip_end(&z);
    *out = z.out;
}

/* -------------------------------------------------------- backup and restore */
/* data/backup/<prefix>-YYYYMMDD-HHMMSS.db next to the database file */
static void backup_path(const char *prefix, char *out, size_t cap) {
    char base[1024], stamp[40];
    time_t t = time(NULL);
    struct tm *tmv = localtime(&t);
    strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", tmv);
    snprintf(base, sizeof base, "%s", data_path);
    char *s = strrchr(base, '/'), *bs = strrchr(base, '\\');
    if (bs && (!s || bs > s)) s = bs;
    if (s) *s = 0;
    else strcpy(base, ".");
    char dir[1100];
    snprintf(dir, sizeof dir, "%s/backup", base);
    uni_mkdir(dir);
    snprintf(out, cap, "%s/%s-%s.db", dir, prefix, stamp);
}
static int backup_to(const char *path) {
    sqlite3_stmt *q = NULL;
    remove(path); /* VACUUM INTO refuses an existing file; the name holds the current second */
    if (sqlite3_prepare_v2(db, "VACUUM INTO ?", -1, &q, 0) != SQLITE_OK) return 0;
    sqlite3_bind_text(q, 1, path, -1, SQLITE_TRANSIENT);
    int ok = sqlite3_step(q) == SQLITE_DONE;
    if (!ok) fprintf(stderr, "Backup failed: %s\n", sqlite3_errmsg(db));
    sqlite3_finalize(q);
    return ok;
}
static int scalar(sqlite3 *c, const char *sql) { return uni_scalar(c, sql); }
/* Tables that make up a ledger, parents first. import_jobs is left out: it describes work in progress on this computer. */
static const char *const TABLES[] = {"profile", "app_settings", "categories", "accounts", "transactions", "budgets", "rules", "reports", "import_batches", "import_exceptions", "import_links", "import_direction", "import_actions"};
#define NTABLES (sizeof TABLES / sizeof TABLES[0])
/* Comma-separated columns that exist in both databases, so a backup from an older version still fits. */
static int shared_cols(const char *table, char *out, size_t cap) {
    char sql[400];
    sqlite3_stmt *q = NULL;
    out[0] = 0;
    snprintf(sql, sizeof sql, "SELECT group_concat('\"'||m.name||'\"',',') FROM pragma_table_info('%s','main') m JOIN pragma_table_info('%s','bak') b ON m.name=b.name", table, table);
    if (sqlite3_prepare_v2(db, sql, -1, &q, 0) == SQLITE_OK && sqlite3_step(q) == SQLITE_ROW) snprintf(out, cap, "%s", col(q, 0));
    if (q) sqlite3_finalize(q);
    return out[0] != 0;
}
static const char *restore_check(const char *path) {
    sqlite3 *c = NULL;
    const char *why = NULL;
    sqlite3_stmt *q = NULL;
    if (sqlite3_open(path, &c) != SQLITE_OK) why = "The file could not be opened as a database.";
    else {
        int intact = 0;
        if (sqlite3_prepare_v2(c, "PRAGMA integrity_check", -1, &q, 0) == SQLITE_OK && sqlite3_step(q) == SQLITE_ROW) intact = !strcmp(col(q, 0), "ok");
        if (q) sqlite3_finalize(q);
        if (!intact) why = "The backup file is damaged (SQLite integrity check failed).";
        else if (scalar(c, "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name IN ('profile','transactions','categories')") != 3) why = "This is a database, but not a Quillpenny backup.";
        else if (scalar(c, "SELECT COUNT(*) FROM sqlite_master WHERE type IN ('trigger','view')")) why = "The file contains triggers or views, which a Quillpenny backup never has.";
        else if (scalar(c, "PRAGMA user_version") > UNI_SCHEMA_VERSION) why = "This backup was made by a newer version of Quillpenny. Update the app first.";
        else if (scalar(c, "SELECT COUNT(*) FROM transactions WHERE typeof(amount_minor)!='integer' OR amount_minor<=0 OR date NOT GLOB '[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]' OR type NOT IN ('expense','income','transfer','refund','adjustment','unspecified')")) why = "The backup contains transactions with impossible dates, types or amounts.";
    }
    if (c) sqlite3_close(c);
    return why;
}
static void restore(const char *body, size_t len) {
    char up[1200], safety[1300], side[1300];
    if (len < 512 || memcmp(body, "SQLite format 3", 16)) {
        error("Choose a Quillpenny backup file (.db).");
        return;
    }
    if (scalar(db, "SELECT COUNT(*) FROM import_jobs WHERE state IN ('queued','extracting','parsing','validating','committing','interpreting')")) {
        error("A statement import is running. Let it finish or cancel it first.");
        return;
    }
    snprintf(up, sizeof up, "%s/data/restore-upload-%p.db", root, (void *)&up);
    FILE *f = fopen(up, "wb");
    int wrote = f && fwrite(body, 1, len, f) == len;
    if (f && fclose(f)) wrote = 0;
    const char *why = wrote ? restore_check(up) : "Could not write the uploaded file.";
    int n = 0;
    if (!why) {
        backup_path("before-restore", safety, sizeof safety);
        if (!backup_to(safety)) why = "Could not back up the current ledger first, so nothing was changed.";
    }
    if (!why) {
        sqlite3_stmt *q = NULL;
        int ok = 0, attached = 0;
        if (sqlite3_prepare_v2(db, "ATTACH ? AS bak", -1, &q, 0) == SQLITE_OK) {
            sqlite3_bind_text(q, 1, up, -1, SQLITE_TRANSIENT);
            attached = sqlite3_step(q) == SQLITE_DONE;
        }
        if (q) sqlite3_finalize(q);
        if (attached) {
            execsql("PRAGMA foreign_keys=OFF");
            ok = execsql("BEGIN IMMEDIATE");
            for (size_t i = NTABLES; ok && i-- > 0;) {
                char sql[200];
                snprintf(sql, sizeof sql, "DELETE FROM main.%s", TABLES[i]);
                ok = execsql(sql);
            }
            for (size_t i = 0; ok && i < NTABLES; i++) {
                char cols[1500], sql[3300];
                if (!shared_cols(TABLES[i], cols, sizeof cols)) continue; /* an older version did not have this table */
                snprintf(sql, sizeof sql, "INSERT INTO main.%s(%s) SELECT %s FROM bak.%s", TABLES[i], cols, cols, TABLES[i]);
                ok = execsql(sql);
            }
            if (ok) ok = execsql("COMMIT");
            if (!ok) execsql("ROLLBACK");
            execsql("DETACH bak");
            execsql("PRAGMA foreign_keys=ON");
        }
        if (!ok) why = "The backup could not be restored. Your ledger was not changed.";
        else n = scalar(db, "SELECT COUNT(*) FROM transactions");
    }
    remove(up);
    snprintf(side, sizeof side, "%s-wal", up);
    remove(side);
    snprintf(side, sizeof side, "%s-shm", up);
    remove(side);
    if (why) {
        error(why);
        return;
    }
    char out[200];
    snprintf(out, sizeof out, "{\"ok\":true,\"transactions\":%d}", n);
    add(out);
}
static void backup(void) {
    char path[1300];
    SBuf b = {0};
    backup_path("quillpenny-backup", path, sizeof path);
    if (!backup_to(path)) {
        error("Could not write the backup file.");
        return;
    }
    FILE *f = fopen(path, "rb");
    char buf[65536];
    size_t n;
    while (f && (n = fread(buf, 1, sizeof buf, f)) > 0) sb_addn(&b, buf, n);
    if (f) fclose(f);
    if (b.failed || !b.n) {
        sb_free(&b);
        error("The backup was saved in data/backup, but it could not be sent to the browser.");
        return;
    }
    resp_take(&b, "application/octet-stream");
}

int export_api(const char *path, const char *method, const char *body, size_t len) {
    SBuf b = {0};
    const char *type;
    if (!strcmp(path, "/api/backup") && !strcmp(method, "POST")) {
        backup();
        return 1;
    }
    if (!strcmp(path, "/api/restore") && !strcmp(method, "POST")) {
        restore(body, len);
        return 1;
    }
    if (strcmp(method, "GET")) return 0;
    if (!strcmp(path, "/api/export/csv")) {
        export_csv(&b);
        type = "text/csv; charset=utf-8";
    } else if (!strcmp(path, "/api/export/json")) {
        export_json(&b);
        type = "application/json";
    } else if (!strcmp(path, "/api/export/xlsx")) {
        export_xlsx(&b);
        type = "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet";
    } else return 0;
    if (b.failed) {
        sb_free(&b);
        error("Not enough memory for this export.");
        return 1;
    }
    resp_take(&b, type);
    return 1;
}
