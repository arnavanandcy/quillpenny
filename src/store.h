/* Import storage, review API and schema migration */
#ifndef QP_STORE_H
#define QP_STORE_H
#include "platform.h"
#include "parse.h"
#define UNI_SCHEMA_VERSION 2
typedef struct {
    long long batch_id;
    int detected, imported, held, duplicates, invalid;
} UCommit;
int uni_scalar(sqlite3 *c, const char *sql);
int uni_migrate(void);
int uni_commit(sqlite3 *c, const URow *rows, int n, const char *provider, const char *doc_hash, const char *filename, long long job_id, const UReport *rep, UCommit *res);
void uni_page_api(const char *body);
void uni_exceptions_api(void);
void uni_bulk_api(const char *body);
void uni_resolve_api(const char *body);
void uni_batches_api(void);
void uni_undo_api(const char *body);
#endif
