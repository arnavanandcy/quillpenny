/* Background AI jobs: reports and statement interpretation */
#include "app.h"

_Atomic int uni_ai_busy_flag = 0; /* set while a statement-import AI call owns the single llama.cpp slot */
_Atomic int ai_job_state = 0;     /* 0 idle, 1 running, 2 success, 3 failed */
char ai_job_message[256] = "No AI job has run yet.";
static char ai_job_payload[100000];
int ai_job_kind = 0; /* 1 report, 2 extraction */
char ai_job_result[65536];
static plat_mutex_t ai_job_mu;
void ai_jobs_init(void) { plat_mutex_init(&ai_job_mu); }
/* State changes go through ai_job_finish() so the message and the state are published together under ai_job_mu. */
static void ai_job_finish(int state, const char *msg) {
    plat_mutex_lock(&ai_job_mu);
    snprintf(ai_job_message, sizeof ai_job_message, "%s", msg);
    ai_job_state = state;
    plat_mutex_unlock(&ai_job_mu);
}
/* Consistent copy for the status route. Returns the state; the result is copied only for a finished extraction. */
int ai_job_snapshot(char *msg, size_t mcap, char *result, size_t rcap, int *kind) {
    plat_mutex_lock(&ai_job_mu);
    int st = ai_job_state;
    snprintf(msg, mcap, "%s", ai_job_message);
    *kind = ai_job_kind;
    if (result && rcap) {
        if (st == 2 && ai_job_kind >= 2) snprintf(result, rcap, "%s", ai_job_result);
        else result[0] = 0;
    }
    plat_mutex_unlock(&ai_job_mu);
    return st;
}
static void ai_job_run(void) {
    char *remote = malloc(512 * 1024);
    int status = 0;
    if (!remote) {
        ai_job_finish(3, "Not enough memory to prepare AI request.");
        return;
    }
    if (!llama_chat_t(ai_job_payload, remote, 512 * 1024, &status, 0)) {
        ai_job_finish(3, "Local model did not respond. Check model status and llama-stderr.log.");
        free(remote);
        return;
    }
    if (status != 200) {
        char m[256];
        snprintf(m, sizeof m, "Model returned HTTP %d. Check llama-stderr.log.", status);
        ai_job_finish(3, m);
        free(remote);
        return;
    }
    if (!model_content(remote, ai_job_result, sizeof ai_job_result) || !ai_job_result[0]) {
        ai_job_finish(3, strstr(remote, "reasoning_content") ? "No final answer returned. The model may have exhausted its token allowance in reasoning; check logs and disable thinking." : "Model returned no usable final answer. Check inference response and llama logs.");
        free(remote);
        return;
    }
    free(remote);
    if (ai_job_kind == 1) {
        sqlite3 *workdb = NULL;
        sqlite3_stmt *stmt = NULL;
        int saved = 0;
        if (sqlite3_open(data_path, &workdb) == SQLITE_OK) {
            sqlite3_busy_timeout(workdb, 5000);
            if (sqlite3_prepare_v2(workdb, "INSERT INTO reports(period,body) VALUES('All time - local AI',?)", -1, &stmt, 0) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, ai_job_result, -1, SQLITE_TRANSIENT);
                saved = sqlite3_step(stmt) == SQLITE_DONE;
            }
            if (stmt) sqlite3_finalize(stmt);
        }
        if (workdb) sqlite3_close(workdb);
        if (!saved) {
            ai_job_finish(3, "AI report generated, but SQLite could not save it.");
            return;
        }
    }
    ai_job_finish(2, ai_job_kind == 1 ? "AI report generated and saved." : "Statement interpretation complete. Review every proposed transaction.");
}
static void ai_worker(void *arg) {
    (void)arg;
    ai_job_run();
}
int start_ai_job(const char *payload, int kind) {
    if (strlen(payload) >= sizeof ai_job_payload) return 0;
    plat_mutex_lock(&ai_job_mu);
    if (ai_job_state == 1 || uni_ai_busy_flag) {
        plat_mutex_unlock(&ai_job_mu);
        return 0;
    }
    strcpy(ai_job_payload, payload);
    ai_job_kind = kind;
    ai_job_result[0] = 0;
    snprintf(ai_job_message, sizeof ai_job_message, "Waiting for local model generation...");
    ai_job_state = 1;
    if (!plat_thread(ai_worker, NULL)) {
        ai_job_state = 3;
        plat_mutex_unlock(&ai_job_mu);
        return 0;
    }
    plat_mutex_unlock(&ai_job_mu);
    return 1;
}
void ai_report_async(void) {
    sqlite3_stmt *q = NULL;
    long long income = 0, expenses = 0, refunds = 0;
    if (sqlite3_prepare_v2(db, "SELECT type,COALESCE(SUM(amount_minor),0) FROM transactions GROUP BY type", -1, &q, 0) != SQLITE_OK) {
        error("Unable to read financial totals.");
        return;
    }
    while (sqlite3_step(q) == SQLITE_ROW) {
        const char *t = (const char *)sqlite3_column_text(q, 0);
        long long v = sqlite3_column_int64(q, 1);
        if (!strcmp(t, "income")) income = v;
        else if (!strcmp(t, "expense")) expenses = v;
        else if (!strcmp(t, "refund")) refunds = v;
    }
    sqlite3_finalize(q);
    if (!income && !expenses && !refunds) {
        error("Record or import transactions before generating a report.");
        return;
    }
    char prompt[12000], cur[16];
    prefs_get("currency", cur, sizeof cur);
    char t1[48], t2[48], t3[48], t4[48];
    money_text(t1, sizeof t1, cur, income);
    money_text(t2, sizeof t2, cur, expenses);
    money_text(t3, sizeof t3, cur, refunds);
    money_text(t4, sizeof t4, cur, income - expenses + refunds);
    int pos = snprintf(prompt, sizeof prompt, "Write a concise personal financial summary in plain English using only these verified %s amounts. Income %s, expenses %s, refunds %s, net %s. Do not invent amounts or transactions. /no_think Answer directly without reasoning text. Top spending categories: ", cur, t1, t2, t3, t4);
    if (sqlite3_prepare_v2(db, "SELECT category,SUM(amount_minor) FROM transactions WHERE type='expense' GROUP BY category ORDER BY SUM(amount_minor) DESC LIMIT 12", -1, &q, 0) == SQLITE_OK) {
        while (sqlite3_step(q) == SQLITE_ROW && pos < (int)sizeof(prompt) - 250) {
            long long a = sqlite3_column_int64(q, 1);
            money_text(t1, sizeof t1, cur, a);
            pos += snprintf(prompt + pos, sizeof(prompt) - pos, "%s %s; ", sqlite3_column_text(q, 0), t1);
        }
        sqlite3_finalize(q);
    }
    char escaped[24000];
    esc(prompt, escaped, sizeof escaped);
    char payload[27000];
    snprintf(payload, sizeof payload, "{\"messages\":[{\"role\":\"system\",\"content\":\"You explain supplied financial facts without inventing data. Answer in under 300 words.\"},{\"role\":\"user\",\"content\":\"%s\"}],\"temperature\":0.2,\"max_tokens\":512,\"stream\":false,\"chat_template_kwargs\":{\"enable_thinking\":false}}", escaped);
    if (!start_ai_job(payload, 1)) {
        error("Another AI job is running, or the background worker could not start.");
        return;
    }
    add("{\"ok\":true,\"state\":\"running\"}");
}
void ai_extract_async(const char *body) {
    char text[60000];
    field(body, "text", text, sizeof text);
    if (strlen(text) < 25) {
        error("No readable statement text was supplied.");
        return;
    }
    if (strlen(text) > 35000) {
        error("Statement text exceeds 35 KB. Import a shorter document or split it into parts.");
        return;
    }
    char prompt[47000];
    snprintf(prompt, sizeof prompt, "Extract transactions ONLY from this SHORT financial statement excerpt. Preserve the exact amounts, dates, and direction. Return ONLY a JSON array of objects with keys date (YYYY-MM-DD), description, type (expense or income), amount (positive decimal string), category (Food,Travel,Shopping,Bills,Entertainment,Education,Health,Other). Do not invent transactions. Ignore opening/closing balances and headings. If uncertain, omit the record. No Markdown. Statement text:\n%s", text);
    char escaped[94000];
    esc(prompt, escaped, sizeof escaped);
    char payload[100000];
    snprintf(payload, sizeof payload, "{\"messages\":[{\"role\":\"system\",\"content\":\"You extract bank statement transactions accurately. Return JSON only. Disable reasoning and output the final array directly.\"},{\"role\":\"user\",\"content\":\"%s\"}],\"temperature\":0,\"max_tokens\":1000,\"stream\":false,\"chat_template_kwargs\":{\"enable_thinking\":false}}", escaped);
    if (!start_ai_job(payload, 2)) {
        error("Another AI job is running, or the background worker could not start.");
        return;
    }
    add("{\"ok\":true,\"state\":\"running\"}");
}
