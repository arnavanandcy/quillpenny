/* Structured bank files: OFX/QFX, QIF, MT940 and CAMT.052/053 (pure C: no database, no network) */
#ifndef QP_FORMATS_H
#define QP_FORMATS_H
#include "parse.h"
enum { FMT_NONE,
       FMT_OFX,
       FMT_QIF,
       FMT_MT940,
       FMT_CAMT };
/* Recognises the format from the content, never from the file name. */
int fmt_detect(const char *text);
const char *fmt_label(int fmt);
/* Reads the file into rows. currency receives the file's ISO currency code or "". text may be modified.
   Returns the number of rows, 0 when the file has none, or -2 when it has more than cap. */
int fmt_parse(int fmt, char *text, URow *rows, int cap, UReport *rep, const UOpts *opts, char currency[4]);
#endif
