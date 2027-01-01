#!/usr/bin/env python3
"""tools/provenance_check.py on small made-up registries."""
import tempfile
import unittest
from pathlib import Path

from provenance_check import check

HEAD = '| Status | Meaning |\n|---|---|\n| data | read |\n| choice | decided |\n\n| ID | Item | Status | Code |\n|---|---|---|---|\n'


class ProvenanceCheck(unittest.TestCase):
    def run_on(self, rows, code='/* PROVENANCE[AB-01] */'):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            for name in ('docs', 'src', 'tools', 'mk'):
                (root / name).mkdir()
            (root / 'docs/PROVENANCE.md').write_text(HEAD + rows, encoding='utf-8')
            (root / 'src/a.c').write_text(code, encoding='utf-8')
            found, errors, untagged = check(root)
            return found, ' '.join(errors), untagged

    def test_good(self):
        rows, errors, untagged = self.run_on('| AB-01 | x | data / choice (why) | `src/a.c` |\n')
        self.assertEqual((rows[0][1:], errors, untagged), (('AB-01', ['data', 'choice'], ['src/a.c']), '', []))

    def test_repeated_id(self):
        self.assertIn('AB-01 is listed twice', self.run_on('| AB-01 | x | data | — |\n| AB-01 | y | data | — |\n')[1])

    def test_status(self):
        self.assertIn('no status', self.run_on('| AB-01 | x | maybe | — |\n')[1])
        self.assertEqual('', self.run_on('| AB-01 | x | the numbers are choices | — |\n')[1])

    def test_missing_file(self):
        self.assertIn('src/b.c, which does not exist', self.run_on('| AB-01 | x | data | `src/b.c` |\n')[1])

    def test_unknown_tag(self):
        self.assertIn('PROVENANCE[CD-07] names no row',
                      self.run_on('| AB-01 | x | data | — |\n', '/* PROVENANCE[AB-01, CD-07] */')[1])

    def test_bar_inside_code(self):
        self.assertEqual('', self.run_on('| AB-01 | `a|b` | data | `src/a.c` |\n')[1])

    def test_unmentioned(self):
        self.assertEqual(1, len(self.run_on('| AB-01 | x | data | `src/a.c` |\n', '/* AB-010 */')[2]))


if __name__ == '__main__':
    unittest.main()
