/* Bank accounts: balances, minimum balances and which transactions belong to which account */
#ifndef QP_ACCOUNTS_H
#define QP_ACCOUNTS_H
#include "platform.h"
#include "parse.h"
int accounts_init(sqlite3 *c);
/* Handles /api/accounts. Returns 1 if the path was handled. */
int accounts_api(const char *path, const char *method, const char *body);
/* After a statement was saved: links the batch to the account and takes over the statement's closing balance. */
void accounts_statement(sqlite3 *c, long long account, long long batch, const URow *rows, int n, const UReport *rep);
/* SQL expression for the account of transaction t: its own choice, else the account of the statement it came from. */
#define TX_ACCOUNT "COALESCE(t.account_id,(SELECT b.account_id FROM import_links l JOIN import_batches b ON b.id=l.batch_id WHERE l.transaction_id=t.id))"
#endif
