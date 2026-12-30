"""Version choice, notes and publication of releases, on an invented repository. No network."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

import release

REPO = 'whoismept/OpenUG2'


class Repo:
    def __init__(self, folder):
        self.dir = Path(folder)
        self.n = 0
        self.git('init', '-q', '-b', 'main')
        self.git('config', 'commit.gpgsign', 'false')

    def git(self, *args, who='owner'):
        env = dict(os.environ, GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_SYSTEM=os.devnull)
        self.n += 1
        for role in ('AUTHOR', 'COMMITTER'):
            env.update({f'GIT_{role}_NAME': who, f'GIT_{role}_EMAIL': f'{self.n % 7}+{who}@users.noreply.github.com',
                        f'GIT_{role}_DATE': f'{1700000000 + self.n * 60} +0000'})
        return subprocess.run(('git',) + args, cwd=self.dir, env=env, check=True, text=True, stdout=subprocess.PIPE,
                              stderr=subprocess.DEVNULL).stdout.strip()

    def commit(self, subject, path='src/a.c', who='owner'):
        (self.dir / path).parent.mkdir(parents=True, exist_ok=True)
        with open(self.dir / path, 'a') as f:
            f.write(subject + '\n')
        self.git('add', '-A')
        self.git('commit', '-q', '-m', subject, who=who)
        return self.git('rev-parse', 'HEAD')

    def pull(self, number, who, title, path='src/b.c'):
        self.git('checkout', '-q', '-b', f'pr{number}')
        self.commit(f'work for {number}', path, who)
        self.git('checkout', '-q', 'main')
        self.git('merge', '-q', '--no-ff', f'pr{number}', '-m', f'Merge pull request #{number} from {who}/pr{number}', '-m', title)


class ReleaseTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.repo = Repo(self.tmp.name)
        (self.repo.dir / 'VERSION').write_text('0.1\n')
        self.repo.commit('Begin')
        self.out = self.repo.dir / '..' / (self.repo.dir.name + '-out')
        self.addCleanup(lambda: __import__('shutil').rmtree(self.out, ignore_errors=True))

    def plan(self, ask=lambda path: None):
        result = release.plan(self.out, REPO, ask, self.repo.dir)
        notes = (self.out / 'notes.md').read_text(encoding='utf-8') if result['release'] == 'true' else ''
        return result, notes

    def test_versions(self):
        v = release.next_version
        self.assertEqual(v('0.1\n', []), 'v0.1.0')
        self.assertEqual(v('0.1', ['v0.1.0', 'v0.1.9', 'v0.1.10', 'preview-abc', 'v0.1']), 'v0.1.11')
        self.assertEqual(v('0.2', ['v0.1.4']), 'v0.2.0')
        for bad, tags in (('0.1.2', []), ('one', []), ('0.1', ['v0.2.0'])):
            with self.assertRaises(SystemExit):
                v(bad, tags)

    def test_only_changes_that_ship(self):
        self.assertEqual(self.plan()[0]['version'], 'v0.1.0')
        self.repo.git('tag', 'v0.1.0')
        self.assertEqual(self.plan()[0]['release'], 'false')          # run again on a released commit
        self.repo.commit('Explain', 'docs/x.md')
        self.repo.commit('Test', 'tools/x_test.c')
        self.assertEqual(self.plan()[0]['release'], 'false')
        self.repo.commit('Fix')
        self.assertEqual(self.plan()[0]['version'], 'v0.1.1')

    def test_people_and_changes(self):
        self.repo.pull(1, 'old', 'First help')
        self.repo.git('tag', 'v0.1.0')
        self.repo.pull(2, 'old', 'Second help')
        self.repo.pull(3, 'newcomer', 'Better wheels')
        self.repo.commit('Louder engines')
        self.repo.commit('Describe engines', 'docs/x.md')
        self.repo.commit('Tidy up', who='robot[bot]')
        self.repo.git('checkout', '-q', '-b', 'development')
        self.repo.commit('Faster loading')
        self.repo.git('checkout', '-q', 'main')
        self.repo.git('merge', '-q', '--no-ff', 'development', '-m', 'Merge pull request #4 from whoismept/development')
        head = self.repo.git('rev-parse', 'HEAD')

        def ask(path):
            if path.endswith(f'commits/{head}/pulls'):
                return [{'merged_at': 'x', 'base': {'ref': 'main'}, 'title': 'The sound update', 'body': '<!-- hint -->\n# New\nYou hear rivals now.'}]
            return {'title': 'Better wheels, @everyone <img src=x>', 'user': {'login': 'Newcomer'}} if path.endswith('pulls/3') else None
        result, notes = self.plan(ask)
        self.assertEqual(result['version'], 'v0.1.1')
        self.assertEqual((self.out / 'title.txt').read_text(), 'OpenUG2 v0.1.1: The sound update')
        self.assertTrue(notes.startswith('### New\nYou hear rivals now.'))
        self.assertIn('- Second help (#2) by @old', notes)
        self.assertIn('(#3) by @Newcomer', notes)
        self.assertNotIn('@everyone', notes)
        self.assertNotIn('<img', notes.replace('\\<img', ''))
        self.assertNotIn('First help', notes)
        self.assertNotIn('#4', notes)
        self.assertNotIn('work for', notes)                            # a pull request's commits are not listed again
        self.assertRegex(notes, r'- Louder engines \([0-9a-f]{7}\) by @owner')
        self.assertIn('Faster loading', notes)
        self.assertLess(notes.index('<details>'), notes.index('Describe engines'))
        self.assertIn('- @old: 1 pull request\n', notes)
        self.assertIn('- @Newcomer: 1 pull request, **first contribution**', notes)
        self.assertNotIn('@robot', notes)
        self.assertIn('compare/v0.1.0...v0.1.1', notes)

    def test_without_github(self):
        self.repo.pull(1, 'friend', 'Help')
        _, notes = self.plan()
        self.assertIn('- Help (#1) by @friend', notes)
        self.assertNotIn('first contribution', notes)                  # everybody is new in the first release

    def test_publish(self):
        packages, notes = self.repo.dir / 'p', self.repo.dir / 'n'
        notes.mkdir()
        (notes / 'notes.md').write_text('a\n' + release.DOWNLOADS + '\nb')
        (notes / 'title.txt').write_text('T')
        for name, (_, _, needed) in release.PACKAGES.items():
            if needed:
                (packages / name).mkdir(parents=True)
                (packages / name / name).write_bytes(b'x' * 100)
        calls = []
        go = lambda version='v0.1.0': release.publish(notes / 'notes.md', version, packages, REPO, 'abc', lambda *a, **k: calls.append(a[0]))
        go()
        self.assertEqual(calls[0][:4], ['gh', 'release', 'create', 'v0.1.0'])
        final = (notes / 'final.md').read_text()
        self.assertIn('releases/download/v0.1.0/OpenUG2-linux-arm64.tar.gz', final)
        self.assertNotIn('windows-arm64', final)                       # only what was built is offered
        self.assertEqual(len((notes / 'SHA256SUMS').read_text().splitlines()), 5)
        with self.assertRaises(SystemExit):
            go('v0.1.0; rm')
        (packages / 'OpenUG2-extra.zip').write_bytes(b'x')
        with self.assertRaises(SystemExit):
            go()
        (packages / 'OpenUG2-extra.zip').unlink()
        (packages / 'OpenUG2-linux-arm64.tar.gz' / 'OpenUG2-linux-arm64.tar.gz').unlink()
        with self.assertRaises(SystemExit):
            go()
        self.assertEqual(len(calls), 1)


if __name__ == '__main__':
    unittest.main()
