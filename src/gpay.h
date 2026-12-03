/* Google Pay and FamX statement readers (V7.5 adapters) */
#ifndef QP_GPAY_H
#define QP_GPAY_H
#include "platform.h"
#define GP_MAX 1200
typedef struct {
    char date[11], desc[512], upi[96], kind[20], category[48], reason[96];
    long long paise;
    int page, valid, auto_ok;
} GPRow;
extern TLS GPRow gp_rows[GP_MAX];
extern TLS int gp_count, gp_unmatched, gp_topups;
extern TLS long long gp_sent, gp_received;
extern TLS long long famx_balances[GP_MAX];
extern TLS int famx_balance_valid[GP_MAX];
extern TLS char uni_self_name[96];
int gp_has(const char *s, const char *term);
int gp_parse(const char *text);
int gp_header_totals(const char *text, long long *sent, long long *received);
int gp_v76_init(void);
int famx_parse(const char *text, long long *deposits, long long *withdrawals);
int famx_header(const char *text, long long *deposit, long long *withdrawal, long long *opening, long long *closing);
void gp_import_api(const char *body);
#endif
