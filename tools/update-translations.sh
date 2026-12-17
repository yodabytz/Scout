#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
# Override these paths on macOS/Windows or installations with multiple Qt versions.
"${LUPDATE:-lupdate}" src -no-obsolete -ts translations/scout_it.ts translations/scout_es.ts translations/scout_de.ts
python3 tools/check-translations.py
"${LRELEASE:-lrelease}" translations/scout_it.ts translations/scout_es.ts translations/scout_de.ts
