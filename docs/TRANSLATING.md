# Translating the interface

English text is written directly in the code. Each other language is one file, `web/lang/<code>.json`, that maps the English text to the translation:

```json
{
 "Save budget": "बजट सहेजें",
 "Page {0} of {1}": "पृष्ठ {0} / {1}"
}
```

`{0}`, `{1}` and so on stand for the changing parts. Every placeholder must appear in the translation; the order can change.

`web/i18n.js` translates the page as it is drawn. Names, descriptions and notes from the ledger are marked `translate="no"` and stay as they are. Messages from the server are translated the same way; a message without a translation is shown in English.

## Improve a translation

Edit the file, reload the page, and check the screen. All translations are first versions, so corrections from native speakers are very welcome. The Hindi file covers every message; the others leave some rare error messages in English.

## Add a language

1. Copy `web/lang/es.json` to `web/lang/<code>.json` and translate the values.
2. Add the code and the language's own name to `I18N_LANGS` in `web/i18n.js`.
3. Add the code to `langs` in `src/prefs.c`.
4. For a right-to-left language, extend the `dir` line in `setLanguage()`.
5. Rebuild, run `python3 tests/test_i18n_browser.py <code>`, choose the language in Settings, and look at every page.

## Add text to the app

Write it in English, then add it to every file in `web/lang/`. `python3 tests/test_i18n_browser.py` walks through the app in each language and fails when something is missing; `--list` prints the missing texts. For text in a `confirm()` box, use `tr('…')`.
