# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

"""Build both native targets from the same UTF-8 catalogs."""
import json
import re
import sys
from pathlib import Path

root = Path(__file__).parent
languages = "en_US zh_CN zh_TW ja_JP ru_RU pt_BR".split()
catalogs = []
for lang in languages:
    data = json.loads((root / "lang" / (lang + ".json")).read_text(encoding="utf8"))
    signature = {k: sorted(re.findall(r"{[^}]+}", v)) for k, v in data.items() if v.strip()}
    if lang == "en_US":
        expected = signature
    if signature != expected or len(signature) != len(data):
        raise ValueError(f"{lang}: inconsistent keys or placeholders")
    catalogs.append(data)

for folder in (root.parent / "windows/ui", root.parent / "android/java", root.parents[1] / "python"):
    for source in folder.rglob("*"):
        if source.suffix not in {".java", ".cpp", ".py"}:
            continue
        text = source.read_text(encoding="utf8")
        keys = set(re.findall(r'(?:\btr|VerSpanText\.format|i18n::format)\("([\w.]+)"', text))
        if source.name == "package_manager.py":
            keys.update(re.findall(r'"((?:status|error|pending)\.\w+)"', text))
        if keys - expected.keys():
            raise ValueError(f"{source}: missing translations {keys - expected.keys()}")

def literal(s):
    return json.dumps(s, ensure_ascii=False)

code = ['namespace verspan::i18n {', 'inline constexpr const char* locales[] = {' + ','.join(map(literal, languages)) + '};',
        'struct Entry { const char* key; const char* text[sizeof(locales)/sizeof(*locales)]; };',
        'inline constexpr Entry entries[] = {']
for k in sorted(expected):
    code.append('{' + literal(k) + ',{' + ','.join(literal(d[k]) for d in catalogs) + '}},')
code += ['};', '}']
out = Path(sys.argv[1])
out.parent.mkdir(parents=True, exist_ok=True)
content = '\n'.join(code) + '\n'
if not out.exists() or out.read_text(encoding='utf8') != content:
    out.write_text(content, encoding='utf8')
