#!/usr/bin/env python3
"""English texts of Singularity: resources/i18n/en.json maps each Italian text
to its English one. The Italian texts are found in the sources:
  - tx("...") in src/app (the interface), loc("...") in the core (messages);
  - every literal between '// i18n: begin' and '// i18n: end' (tables whose
    texts are translated where they are shown);
  - EXTRA below (texts built at run time).

  scripts/i18n.py check          missing and unused translations (exit 1 if missing)
  scripts/i18n.py todo FILE      writes the missing texts, numbered, to FILE
  scripts/i18n.py merge TODO EN  adds the translations: EN has lines "N<TAB>English",
                                 N as numbered in TODO; \\n and \\t as escapes
"""
import json, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TABLE = os.path.join(ROOT, 'resources', 'i18n', 'en.json')
EXTRA = ['Foglio', 'Grafico', 'Layout', 'Nota']
LIT = r'"((?:[^"\\]|\\.)*)"'


def unescape(s):
    return (s.encode('latin-1', 'backslashreplace').decode('unicode_escape')
            if '\\' in s else s)


def c_unescape(body):
    out, i = [], 0
    while i < len(body):
        c = body[i]
        if c == '\\' and i + 1 < len(body):
            n = body[i + 1]
            out.append({'n': '\n', 't': '\t', '"': '"', '\\': '\\', "'": "'"}.get(n, n))
            i += 2
        else:
            out.append(c)
            i += 1
    return ''.join(out)


def strip_comments(src):
    # keep the i18n markers, drop other comments (not inside strings)
    out, i, n = [], 0, len(src)
    while i < n:
        if src.startswith('// i18n:', i):
            j = src.find('\n', i)
            out.append(src[i:j]); i = j; continue
        if src.startswith('//', i):
            i = src.find('\n', i); i = n if i < 0 else i; continue
        if src.startswith('/*', i):
            i = src.find('*/', i) + 2; continue
        if m := re.compile(r'R"(\w*)\(').match(src, i):  # as it is: nothing in it is a text
            i = src.find(')' + m[1] + '"', i) + len(m[1]) + 2; continue
        if src[i] == "'":
            j = i + 1
            while src[j] != "'":
                j += 2 if src[j] == '\\' else 1
            out.append(src[i:j + 1]); i = j + 1; continue
        if src[i] == '"':
            j = i + 1
            while src[j] != '"':
                j += 2 if src[j] == '\\' else 1
            out.append(src[i:j + 1]); i = j + 1; continue
        out.append(src[i]); i += 1
    return ''.join(out)


def texts():
    found = {}
    for d in ('src/app', 'src/core', 'src/eis', 'src/volt', 'src/chrom', 'src/peaks', 'src/stats', 'src/dsp', 'src/electro'):
        for f in sorted(os.listdir(os.path.join(ROOT, d))):
            if not f.endswith(('.cpp', '.h')) or f in ('Demo.cpp', 'DemoMcp.cpp', 'DemoMethods.cpp', 'DemoGraphs.cpp', 'DemoPeaks.cpp', 'DemoSheets.cpp', 'DemoReport.cpp', 'Examples.cpp', 'Report.cpp'):
                continue
            path = os.path.join(d, f)
            src = strip_comments(open(os.path.join(ROOT, path), encoding='utf-8').read())
            # calls: tx("a" "b") / loc("a")
            for m in re.finditer(r'\b(?:tx|loc)\(\s*((?:' + LIT + r'\s*)+)\)', src):
                t = ''.join(c_unescape(x) for x in re.findall(LIT, m.group(1)))
                found.setdefault(t, path)
            # tables
            for m in re.finditer(r'// i18n: begin.*?\n(.*?)// i18n: end', src, re.S):
                for x in re.findall(LIT, m.group(1)):
                    t = c_unescape(x)
                    if re.search(r'[a-zà-ù]{2}', t) and (' ' in t or re.match(r'[A-ZÀ-Ý][a-zà-ù]', t)):
                        found.setdefault(t, path)
    for t in EXTRA:
        found.setdefault(t, 'EXTRA')
    return found


def load():
    return json.load(open(TABLE, encoding='utf-8')) if os.path.exists(TABLE) else {}


def save(table):
    with open(TABLE, 'w', encoding='utf-8') as f:
        json.dump(dict(sorted(table.items())), f, ensure_ascii=False, indent=1)
        f.write('\n')


def esc(s):
    return s.replace('\\', '\\\\').replace('\n', '\\n').replace('\t', '\\t')


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else 'check'
    found, table = texts(), load()
    missing = [t for t in found if t not in table]
    if cmd == 'check':
        unused = [t for t in table if t not in found]
        for t in missing:
            print('missing:', esc(t), ' (' + found[t] + ')')
        for t in unused:
            print('unused: ', esc(t))
        print(f'{len(found)} texts, {len(found) - len(missing)} translated, {len(missing)} missing, {len(unused)} unused')
        sys.exit(1 if missing else 0)
    if cmd == 'todo':
        with open(sys.argv[2], 'w', encoding='utf-8') as f:
            for k, t in enumerate(missing, 1):
                f.write(f'{k}\t{esc(t)}\n')
        print(len(missing), 'texts to translate')
    elif cmd == 'merge':
        todo = {}
        for line in open(sys.argv[2], encoding='utf-8'):
            k, t = line.rstrip('\n').split('\t', 1)
            todo[k] = c_unescape(t)
        n = 0
        for line in open(sys.argv[3], encoding='utf-8'):
            if not line.strip():
                continue
            k, en = line.rstrip('\n').split('\t', 1)
            table[todo[k]] = c_unescape(en)
            n += 1
        save(table)
        print(n, 'translations added')


if __name__ == '__main__':
    main()
