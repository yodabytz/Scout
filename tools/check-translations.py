#!/usr/bin/env python3
"""Validate complete Qt catalogs, format placeholders and compiled catalog presence."""
from pathlib import Path
import collections, re, sys, xml.etree.ElementTree as ET
root = Path(__file__).resolve().parents[1]
keys = None
for language in ('it', 'es', 'de'):
    path = root / 'translations' / f'scout_{language}.ts'
    tree = ET.parse(path)
    seen = set()
    for context in tree.findall('context'):
        for message in context.findall('message'):
            source = message.findtext('source') or ''
            translation = message.find('translation')
            key = (context.findtext('name'), source)
            assert key not in seen, (path, 'duplicate', key)
            seen.add(key)
            assert translation is not None and not translation.get('type'), (path, 'unfinished', key)
            text = ''.join(translation.itertext())
            assert text.strip(), (path, 'empty', key)
            tokens = lambda s: collections.Counter(re.findall(r'%(?:L?\d+|n)', s))
            assert tokens(source) == tokens(text), (path, 'placeholders', key)
            # File extensions, wildcard filters and inline HTML tags must survive translation.
            for code in re.findall(r'<code>.*?</code>|\*\.[\w.]+', source):
                assert code in text, (path, 'technical token', code)
            tags = lambda s: collections.Counter(re.findall(r'</?[a-zA-Z][^>]*>', s))
            assert tags(source) == tags(text), (path, 'HTML structure', key)
    if keys is not None: assert keys == seen, (path, 'catalog coverage differs')
    keys = seen
    assert (root / 'translations' / f'scout_{language}.qm').is_file()
    print(f'{language}: {len(seen)} complete entries; placeholders, HTML and file filters valid')
