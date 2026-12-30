/* The three suggestion buttons on the Insights page */
#ifndef QP_ASK_H
#define QP_ASK_H
#include "platform.h"
/* Handles POST /api/ask {question: save|top|compare, month: YYYY-MM, explain: 0|1}. Returns 1 if handled. */
int ask_api(const char *path, const char *method, const char *body);
#endif
