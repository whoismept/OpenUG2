#!/usr/bin/env python3
"""Keep docs/PROVENANCE.md and the code in step (make provenance-check).

Fails when an ID is listed twice, a row's status holds no word of the registry's list, a listed file is gone, or
a PROVENANCE[ID] tag in the code names no row. Rows whose files do not mention them are counted; --untagged names them."""
import re
import sys
from collections import Counter
from pathlib import Path

ID = r'[A-Z]+(?:-[A-Z]+)*-(?:\d+|[A-Z]+)'
ROW = re.compile(rf'^\| ({ID}) \|')
TAG = re.compile(r'PROVENANCE\[([^\]\n]+)\]')
# The forms a status takes inside a longer sentence.
FORMS = {'choices': 'choice', 'chosen': 'choice', 'guess': 'guessed', 'retail': 'data', 'measured': 'observed',
         'seen': 'observed', 'testimony': 'reported', 'published': 'reported'}
CODE = re.compile(r'`([\w./-]+\.\w+)`')
SOURCES = ('.c', '.h', '.m', '.mm', '.py', '.sh', '.mk')


def cells(line):
    """The cells of a table row; a bar inside backquotes or after a backslash belongs to the text."""
    out, cell, quoted, previous = [], '', False, ''
    for ch in line.strip()[1:]:
        if ch == '`':
            quoted = not quoted
        if ch == '|' and not quoted and previous != '\\':
            out.append(cell.strip())
            cell = ''
        else:
            cell += ch
        previous = ch
    return out


def registry(text):
    """Each row as (line, id, the listed statuses it holds, files)."""
    statuses, rows, listing = set(), [], False
    for number, line in enumerate(text.splitlines(), 1):
        if line.startswith('| Status |'):
            listing = True
        elif listing and not line.startswith('|'):
            listing = False
        elif listing and not line.startswith('|---'):
            statuses.add(cells(line)[0])
        elif ROW.match(line):
            row = cells(line)
            words = re.findall(r'[a-z]+', row[2].lower()) if len(row) > 2 else []
            words = list(dict.fromkeys(FORMS.get(w, w) for w in words))
            rows.append((number, row[0], words, CODE.findall(row[3]) if len(row) > 3 else []))
    return [(n, i, [w for w in words if w in statuses], f) for n, i, words, f in rows]


def check(root):
    rows = registry((root / 'docs/PROVENANCE.md').read_text(encoding='utf-8'))
    errors, seen, tags, texts = [], {}, {}, {}
    for folder in ('src', 'tools', 'mk'):
        for path in sorted((root / folder).rglob('*')):
            if path.suffix in SOURCES and not path.name.startswith('provenance_check'):
                file = path.relative_to(root).as_posix()
                texts[file] = path.read_text(encoding='utf-8', errors='replace')
                for found in TAG.findall(texts[file]):
                    for name in re.findall(ID, found):
                        tags.setdefault(name, set()).add(file)
    untagged = []
    for line, name, words, files in rows:
        where = f'docs/PROVENANCE.md:{line}: {name}'
        if name in seen:
            errors.append(f'{where} is listed twice, first on line {seen[name]}')
        seen.setdefault(name, line)
        if not words:
            errors.append(f'{where} has no status of the list')
        errors += [f'{where} names {f}, which does not exist' for f in files if not (root / f).is_file()]
        if files and not any(re.search(rf'\b{name}\b', texts.get(f, '')) for f in files):
            untagged.append(f'{where} is not mentioned in {", ".join(files)}')
    for name in sorted(set(tags) - set(seen)):
        errors.append(f'{", ".join(sorted(tags[name]))}: PROVENANCE[{name}] names no row')
    return rows, errors, untagged


def main():
    rows, errors, untagged = check(Path(__file__).resolve().parent.parent)
    print('\n'.join(errors + (untagged if '--untagged' in sys.argv else [])))
    counts = Counter(w for _, _, words, _ in rows for w in words)
    print(f'provenance-check: {len(rows)} rows, {len(errors)} errors, {len(untagged)} not mentioned in their files')
    print('  ' + ', '.join(f'{w} {n}' for w, n in counts.most_common()))
    return bool(errors)


if __name__ == '__main__':
    sys.exit(main())
