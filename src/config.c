/* Runtime configuration */
#include "app.h"

/* Runtime configuration: folders, port and the per-launch session token. */
char root[1024] = ".";
char data_path[1024] = "data/ledger.db";
char token[80];
int server_port = 8765;
