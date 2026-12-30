/* Optional OCR for scanned PDFs (Poppler pdftoppm + Tesseract, both run locally) */
#ifndef QP_OCR_H
#define QP_OCR_H
#include "platform.h"
#define OCR_MAX_PAGES 40
int ocr_available(void);
/* Reads up to OCR_MAX_PAGES pages. work: path prefix for temporary files. progress returns 1 to stop.
   Returns malloc'd text (pages separated by form feeds) or NULL. */
char *ocr_pdf(const char *pdf, const char *work, int *pages, int (*progress)(void *, int page), void *ctx);
#endif
