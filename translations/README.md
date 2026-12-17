# Scout interface translations

Scout ships English (source), Italian, Spanish and German. Settings → Language selects a language or the system language. The choice is application-wide, takes effect on the next launch, and never changes profile names, credentials, article contents, spelling dictionaries or NNTP protocol fields. An unsupported language or a missing entry falls back to English. Regional system locales such as de-CH and es-MX select the corresponding supported language.

Edit `scout_it.ts`, `scout_es.ts` or `scout_de.ts` with Qt Linguist or an XML editor. Preserve placeholders such as `%1`, HTML tags, technical field names and file filters. The compiled `.qm` files are included in the application resources so installed and portable applications work offline without external language files. Language names in the selector remain native names so users can recover from an accidental selection.

Run `tools/update-translations.sh` with Qt's `lupdate` and `lrelease` on PATH, or set LUPDATE and LRELEASE to their paths. Resolve every unfinished entry before compiling. Run `python3 tools/check-translations.py` and the CTest suite before release. The language tests verify compiled catalogs against every source entry, fallback, settings persistence, menus, profile controls, help and composer rendering. For another language, add a catalog, its compiled resource, supported locale code, native selector label and tests.

Standard Qt buttons and dialogs use bundled Qt base translations; see `qt/COPYRIGHT`. These are Qt 6.4.2 catalogs, usable with the application's supported Qt 6 runtimes. Qt or operating-system error details supplied externally may use the platform's language. UI translations do not translate posts or replace the spelling dictionary. The current basic word-list spelling checker is separate from this feature.

The initial Italian, Spanish and German translations were authored for this release. Automated checks verify technical completeness; linguistic review by native speakers is welcome and is not claimed by those checks.
