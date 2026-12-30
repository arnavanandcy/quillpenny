/* Optional OCR for scanned PDFs (Poppler pdftoppm + Tesseract, both run locally).
   OCR can misread a digit, so the caller sends every row it produces to the review queue. */
#include "app.h"

static _Atomic int have_ocr = -1;
int ocr_available(void) {
    if (have_ocr < 0) {
        static const char *const v[] = {"--version", NULL};
        static const char *const pv[] = {"-v", NULL};
        have_ocr = proc_run("tesseract", "tesseract", v, 15) == 0 && proc_run("poppler", "pdftoppm", pv, 15) >= 0;
    }
    return have_ocr;
}
char *ocr_pdf(const char *pdf, const char *work, int *pages, int (*progress)(void *, int page), void *ctx) {
    SBuf out = {0};
    char png[1400], txt[1400], num[16];
    snprintf(png, sizeof png, "%s.png", work);
    snprintf(txt, sizeof txt, "%s.txt", work);
    *pages = 0;
    for (int page = 1; page <= OCR_MAX_PAGES; page++) {
        if (progress && progress(ctx, page)) break;
        snprintf(num, sizeof num, "%d", page);
        remove(png);
        remove(txt);
        const char *const ppm[] = {"-r", "300", "-gray", "-png", "-singlefile", "-f", num, "-l", num, pdf, work, NULL};
        if (proc_run("poppler", "pdftoppm", ppm, 120) != 0) break;
        FILE *f = fopen(png, "rb");
        if (!f) break; /* past the last page */
        fclose(f);
        /* psm 6 = one uniform block of text, which keeps table rows on one line; the spacing keeps the columns apart */
        const char *const tess[] = {png, work, "--psm", "6", "-c", "preserve_interword_spaces=1", NULL};
        int rc = proc_run("tesseract", "tesseract", tess, 180);
        remove(png);
        f = rc == 0 ? fopen(txt, "rb") : NULL;
        if (!f) break;
        char buf[8192];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0)
            for (size_t i = 0; i < n; i++)
                if (buf[i] && buf[i] != '\f') sb_addn(&out, buf + i, 1);
        fclose(f);
        remove(txt);
        sb_add(&out, "\f");
        *pages = page;
    }
    remove(png);
    if (out.failed || !*pages) sb_free(&out);
    return out.p;
}
