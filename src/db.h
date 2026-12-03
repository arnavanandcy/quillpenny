/* SQLite connection and schema */
#ifndef QP_DB_H
#define QP_DB_H
#include "platform.h"
extern TLS sqlite3 *db;
int execsql(const char *sql);
int initdb(void);
int db_open_thread(void);
void db_close_thread(void);
#endif
