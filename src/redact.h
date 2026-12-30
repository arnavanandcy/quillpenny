/* Hides personal details in statement text while keeping its layout, for bug reports */
#ifndef QP_REDACT_H
#define QP_REDACT_H
#include "platform.h"
/* Handles POST /api/redact {text} or {base64: PDF}. Returns 1 if handled. */
int redact_api(const char *path, const char *method, const char *body);
/* In place. The number and position of the visible characters do not change. */
void redact_text(char *text);
#endif
