/* Durable import jobs and their worker thread */
#ifndef QP_JOBS_H
#define QP_JOBS_H
#include "platform.h"
#include "parse.h"
#include "store.h"
extern _Atomic int uni_job_busy;
void uni_lock(void);
void uni_unlock(void);
void uni_sleep_ms(int ms);
void uni_load_self_name(sqlite3 *c);
int uni_start_worker(void);
int uni_run_pdftotext(const char *in, const char *out, char *err, size_t cap);
void uni_job_start_api(const char *body);
void uni_job_list_api(void);
void uni_job_simple_api(const char *body, const char *action);
#endif
