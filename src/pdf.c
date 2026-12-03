/* PDF text extraction through Poppler pdftotext */
#include "app.h"

void pdf_extract_api(const char *body) {
    char *encoded = malloc(10 * 1024 * 1024), *text = malloc(650000), *escaped = malloc(1300000);
    if (!encoded || !text || !escaped) {
        error("Insufficient memory for PDF extraction.");
        goto done;
    }
    field(body, "base64", encoded, 10 * 1024 * 1024);
    size_t max = 7 * 1024 * 1024, n = 0;
    unsigned char *bytes = malloc(max);
    if (!bytes) {
        error("Insufficient memory for PDF bytes.");
        goto done;
    }
    if (!decode64(encoded, bytes, max, &n) || n < 8 || memcmp(bytes, "%PDF-", 5)) {
        free(bytes);
        error("Invalid PDF file or file exceeds 7 MB.");
        goto done;
    }
    char input[1200], output[1200], cmd[3000];
    snprintf(input, sizeof input, "%s/data/quillpenny_extract_input.pdf", root);
    snprintf(output, sizeof output, "%s/data/quillpenny_extract_output.txt", root);
    FILE *fp = fopen(input, "wb");
    if (!fp) {
        free(bytes);
        error("Cannot create temporary PDF file.");
        goto done;
    }
    fwrite(bytes, 1, n, fp);
    fclose(fp);
    free(bytes);
#ifdef _WIN32
    /* CreateProcess avoids cmd.exe quoting rules that broke V7.4's flat Poppler installation. */
    char exe[1400], winargs[3500];
    snprintf(exe, sizeof exe, "%s\\runtime\\poppler\\pdftotext.exe", root);
    snprintf(winargs, sizeof winargs, "\"%s\" -layout -enc UTF-8 \"%s\" \"%s\"", exe, input, output);
    STARTUPINFOA si = {0};
    PROCESS_INFORMATION pi = {0};
    si.cb = sizeof si;
    int rc = -1;
    if (CreateProcessA(exe, winargs, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        DWORD wait = WaitForSingleObject(pi.hProcess, 45000);
        DWORD exitcode = 1;
        if (wait == WAIT_TIMEOUT) TerminateProcess(pi.hProcess, 1);
        else if (GetExitCodeProcess(pi.hProcess, &exitcode)) rc = (int)exitcode;
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
#else
    snprintf(cmd, sizeof cmd, "pdftotext -layout -enc UTF-8 \"%s\" \"%s\" >/dev/null 2>&1", input, output);
    int rc = system(cmd);
#endif
    remove(input);
    if (rc != 0) {
        error("Poppler pdftotext failed or is missing. On Windows place Poppler binaries in runtime/poppler/ (including DLLs). See README.md.");
        goto done;
    }
    fp = fopen(output, "rb");
    if (!fp) {
        error("PDF extractor returned no text file.");
        goto done;
    }
    size_t len = fread(text, 1, 649999, fp);
    fclose(fp);
    remove(output);
    text[len] = 0;
    if (len < 25) {
        error("No selectable PDF text found. OCR is not included in this revision.");
        goto done;
    }
    esc(text, escaped, 1300000);
    add("{\"ok\":true,\"text\":\"");
    add(escaped);
    add("\",\"truncated\":");
    add(len == 649999 ? "true}" : "false}");
done:
    free(encoded);
    free(text);
    free(escaped);
}
