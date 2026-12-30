#!/usr/bin/env python3
"""Version, notes and publication of a release. Run by .github/workflows/release.yml; see docs/RELEASING.md.

  release.py plan --out DIR     decide on a version for HEAD and write its notes
  release.py publish --notes FILE --version V --packages DIR   check the packages and put them out

Everything read from GitHub or from commits (titles, names, texts) is other people's writing: it goes into the notes as
text only, never into a shell and never as a mention of somebody who did not contribute.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys

# file name -> how the download table describes it. The required ones hold a release back when they are missing.
PACKAGES = {
    'OpenUG2-windows-x86_64.zip': ('Windows, x86-64', '64-bit Windows 10 or 11', True),
    'OpenUG2-windows-arm64.zip': ('Windows, ARM64 (experimental)', 'Windows 11 on ARM', False),
    'OpenUG2-linux-x86_64.tar.gz': ('Linux, x86-64', 'glibc 2.35 or newer (Ubuntu 22.04 on)', True),
    'OpenUG2-linux-arm64.tar.gz': ('Linux, ARM64', 'glibc 2.35 or newer (Ubuntu 22.04 on)', True),
    'OpenUG2-macos-arm64.tar.gz': ('macOS, Apple Silicon', 'macOS 15 or newer', True),
    'OpenUG2-macos-x86_64.tar.gz': ('macOS, Intel', 'macOS 15 or newer', True),
}
DOWNLOADS = '<!-- downloads -->'
SHIPPED = ('src/', 'third_party/', 'mk/', 'Makefile', 'VERSION', 'tools/package_', 'tools/release_build.sh')
MAX_DIRECT = 60
MAX_NOTES = 120000          # GitHub refuses bodies over 125000 characters


def git(*args, cwd=None):
    return subprocess.run(('git',) + args, cwd=cwd, check=True, text=True, stdout=subprocess.PIPE,
                          encoding='utf-8', errors='replace').stdout.strip(' \n')     # not the separators read_commits asks for


def api(path):
    """GitHub's answer, or None: notes are written without it rather than not at all."""
    try:
        done = subprocess.run(('gh', 'api', path), text=True, capture_output=True, timeout=60, encoding='utf-8')
        return json.loads(done.stdout) if done.returncode == 0 else None
    except (OSError, ValueError, subprocess.TimeoutExpired):
        return None


# ---- version -------------------------------------------------------------------------------------------------------

def parse_version(tag):
    m = re.fullmatch(r'v(\d+)\.(\d+)\.(\d+)', tag)
    return tuple(map(int, m.groups())) if m else None


def next_version(line, tags):
    """VERSION holds MAJOR.MINOR; the last number counts up by itself and starts again at 0 with a new line."""
    m = re.fullmatch(r'(\d+)\.(\d+)', line.strip())
    if not m:
        raise SystemExit(f'VERSION must read MAJOR.MINOR, for example 0.1; it reads {line.strip()!r}')
    want = tuple(map(int, m.groups()))
    known = [v for v in map(parse_version, tags) if v]
    if known and want < max(known)[:2]:
        raise SystemExit(f'VERSION {line.strip()} is older than the released v{".".join(map(str, max(known)))}')
    return 'v%d.%d.%d' % (*want, max((v[2] for v in known if v[:2] == want), default=-1) + 1)


def last_release(cwd=None):
    """The newest version among HEAD's ancestors, else the newest preview, else None."""
    tags = git('tag', '--merged', 'HEAD', '--sort=-creatordate', cwd=cwd).split()
    versions = sorted((t for t in tags if parse_version(t)), key=parse_version)
    return versions[-1] if versions else next((t for t in tags if t.startswith('preview-')), None)


# ---- what changed --------------------------------------------------------------------------------------------------

def login_of(name, email):
    m = re.fullmatch(r'(?:\d+\+)?([A-Za-z0-9-]+)@users\.noreply\.github\.com', email)
    return m.group(1) if m else None


def shipped(paths):
    return any(p.startswith(SHIPPED) for p in paths)


def read_commits(base, cwd=None):
    """HEAD's commits since base, newest first."""
    span = f'{base}..HEAD' if base else 'HEAD'
    out = git('log', '--name-only', '--format=%x1e%H%x1f%P%x1f%an%x1f%ae%x1f%s%x1f%b%x1f', span, cwd=cwd)
    commits = []
    for part in out.split('\x1e')[1:]:
        sha, parents, name, email, subject, body, files = part.split('\x1f', 6)
        commits.append({'sha': sha, 'parents': parents.split(), 'name': name, 'login': login_of(name, email),
                        'subject': subject.strip(), 'body': body.strip(), 'files': files.split('\n')[1:]})
        commits[-1]['files'] = [f for f in commits[-1]['files'] if f]
    return commits


def collect(commits, repo, ask=api, cwd=None):
    """Pull requests and the commits that came without one."""
    owner = repo.split('/')[0].lower()
    pulls, inside, asked = {}, set(), []
    for c in commits:
        m = re.match(r'Merge pull request #(\d+) from ([^/\s]+)/(\S+)', c['subject'])
        squash = None if m or len(c['parents']) > 1 else re.search(r'\(#(\d+)\)$', c['subject'])
        if m and m.group(2).lower() == owner and m.group(3) in ('development', 'main'):
            continue                                   # a promotion: what it carries is listed by itself
        if not m and not squash:
            continue
        number = int((m or squash).group(1))
        if m and len(c['parents']) == 2:
            inside.update(git('rev-list', f'{c["parents"][0]}..{c["parents"][1]}', cwd=cwd).split())
        inside.add(c['sha'])
        title = (c['body'].split('\n')[0] if m else c['subject'][:squash.start()]) or c['subject']
        asked.append((number, title, m.group(2) if m else c['login']))
    with ThreadPoolExecutor(8) as pool:
        answers = list(pool.map(lambda a: ask(f'repos/{repo}/pulls/{a[0]}') or {}, asked))
    for (number, title, login), seen in zip(asked, answers):
        pulls[number] = {'number': number, 'title': (seen.get('title') or title).strip(),
                         'login': (seen.get('user') or {}).get('login') or login}
    direct = [c for c in commits if c['sha'] not in inside and len(c['parents']) < 2]
    return [pulls[n] for n in sorted(pulls, reverse=True)], direct


# ---- the text ------------------------------------------------------------------------------------------------------

def plain(text, limit=200):
    """One line of somebody else's text: no markup, no mentions, no references."""
    text = ' '.join(text.split())
    if len(text) > limit:
        text = text[:limit - 1].rstrip() + '…'
    text = re.sub(r'([\\`*_\[\]<>|~])', r'\\\1', text)
    text = re.sub(r'(?i)\b(https?)://', '\\1:\u200b//', text)
    return re.sub(r'([@#])(?=\w)', '\\1\u200b', text)


def is_bot(login):
    return not login or login.endswith('[bot]')


def about(pull):
    """Title and text of the pull request that brought the version to main: the description its author wrote."""
    if not pull:
        return '', ''
    title, body = (pull.get('title') or '').strip(), (pull.get('body') or '').replace('\r\n', '\n')
    if re.search(r'(?i)\b(development|main)\b', title):
        title = ''                                     # "Merge development into main" says nothing about the version
    body = re.sub(r'<!--.*?-->', '', body, flags=re.S).strip()
    if len(body) > 8000:
        body = body[:8000].rstrip() + '…'
    return title, re.sub(r'(?m)^#{1,3} ', '### ', body)      # its headings below the notes' own


def change_lines(direct):
    return [f'- {plain(c["subject"])} ({c["sha"][:7]})' + ('' if is_bot(c['login']) else f' by @{c["login"]}') for c in direct]


def write_notes(version, base, head, repo, pulls, direct, description, earlier):
    game = [c for c in direct if shipped(c['files'])]
    rest = [c for c in direct if not shipped(c['files'])]
    out = []
    if description:
        out += [description, '']
    else:
        out += [f'{len(pulls)} contributions and {len(game)} further changes to the game since {base or "the beginning"}.', '']
    out += ['## Downloads', '', DOWNLOADS, '',
            'The game itself is not included: you need your own copy of Need for Speed Underground 2. Unpack the whole archive and'
            ' run it with the folder that holds `CARS`, `TRACKS` and `GLOBAL`:', '',
            '```sh', './openug2 --path "/path/to/Underground 2"', '```', '',
            f'On Windows it is `openug2.exe`. [Requirements and first steps](https://github.com/{repo}/blob/{version}/docs/TEST_BUILDS.md)'
            ' · compare a download with `SHA256SUMS`.', '']
    if pulls:
        out += ['## Contributions', '']
        out += [f'- {plain(p["title"])} (#{p["number"]})' + ('' if is_bot(p['login']) else f' by @{p["login"]}') for p in pulls]
        out += ['']
    if game:
        out += ['## Other changes to the game', ''] + change_lines(game[:MAX_DIRECT])
        if len(game) > MAX_DIRECT:
            out += [f'- and {len(game) - MAX_DIRECT} earlier ones, in the full list below']
        out += ['']
    if rest:
        out += ['<details><summary>Documentation, tests and tools: %d changes</summary>' % len(rest), ''] + change_lines(rest[:MAX_DIRECT])
        out += ['', '</details>', '']
    people = {}
    for p in pulls:
        if not is_bot(p['login']):
            people.setdefault(p['login'], [0, 0])[0] += 1
    for c in direct:
        if not is_bot(c['login']):
            people.setdefault(c['login'], [0, 0])[1] += 1
    if people:
        known = {e.lower() for e in earlier}
        out += ['## Thanks to', '']
        for who, (n, m) in sorted(people.items(), key=lambda kv: (-kv[1][0], -kv[1][1], kv[0].lower())):
            did = [f'{n} pull request{"s"[:n != 1]}'] * (n > 0) + [f'{m} commit{"s"[:m != 1]}'] * (m > 0)
            out += [f'- @{who}: {" and ".join(did)}' + ('' if who.lower() in known or base is None else ', **first contribution**')]
        out += ['']
    if base:
        out += [f'**Every change:** https://github.com/{repo}/compare/{base}...{version}', '']
    out += [f'Built from {head} by the [release workflow](https://github.com/{repo}/blob/{version}/docs/RELEASING.md). Each package'
            ' was compiled on its own kind of machine, passed the tests that need no game data and started from its unpacked archive.'
            ' That does not show how it runs on your graphics card; please report what you see.']
    text = '\n'.join(out)
    return text if len(text) <= MAX_NOTES else text[:MAX_NOTES] + '\n…'


def earlier_people(base, cwd=None):
    if not base:
        return set()
    people = {login_of('', e) for e in git('log', '--format=%ae', base, cwd=cwd).split('\n')}
    people |= {m.group(1) for m in re.finditer(r'(?m)^Merge pull request #\d+ from ([^/\s]+)/', git('log', '--merges', '--format=%s', base, cwd=cwd))}
    return {p for p in people if p}


def plan(out, repo, ask=api, cwd=None):
    head = git('rev-parse', 'HEAD', cwd=cwd)
    done = [t for t in git('tag', '--points-at', 'HEAD', cwd=cwd).split() if parse_version(t)]
    if done:
        return {'release': 'false', 'reason': f'{head[:12]} is already {done[0]}'}
    base = last_release(cwd)
    if base and parse_version(base) and not shipped(git('diff', '--name-only', base, 'HEAD', cwd=cwd).split('\n')):
        return {'release': 'false', 'reason': f'nothing that ships has changed since {base}'}
    version = next_version((Path(cwd or '.') / 'VERSION').read_text(encoding='utf-8'), git('tag', cwd=cwd).split())
    commits = read_commits(base, cwd)
    pulls, direct = collect(commits, repo, ask, cwd)
    brought = [p for p in ask(f'repos/{repo}/commits/{head}/pulls') or []
               if p.get('merged_at') and (p.get('base') or {}).get('ref') == 'main']
    title, description = about(brought[0] if brought else None)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    (out / 'notes.md').write_text(write_notes(version, base, head, repo, pulls, direct, description, earlier_people(base, cwd)), encoding='utf-8')
    (out / 'title.txt').write_text(f'OpenUG2 {version}' + (f': {" ".join(title.split())[:80]}' if title else ''), encoding='utf-8')
    return {'release': 'true', 'version': version, 'reason': f'{version}, changes since {base or "the beginning"}'}


# ---- publication ---------------------------------------------------------------------------------------------------

def gather(folder):
    found = {}
    for path in sorted(Path(folder).rglob('OpenUG2-*')):
        if path.is_file():
            if path.name not in PACKAGES or path.name in found or not path.stat().st_size:
                raise SystemExit(f'unexpected, doubled or empty package: {path}')
            found[path.name] = path
    missing = [n for n, (_, _, needed) in PACKAGES.items() if needed and n not in found]
    if missing:
        raise SystemExit('missing packages: ' + ', '.join(missing))
    return found


def download_table(found, repo, version):
    rows = ['| System | Download | Needs |', '| --- | --- | --- |']
    for name, (system, needs, _) in PACKAGES.items():
        if name in found:
            size = found[name].stat().st_size / 1e6
            rows.append(f'| {system} | [{name}](https://github.com/{repo}/releases/download/{version}/{name}) ({size:.1f} MB) | {needs} |')
    return '\n'.join(rows)


def publish(notes, version, packages, repo, head, run=subprocess.run):
    if not parse_version(version):
        raise SystemExit(f'not a version: {version!r}')
    found = gather(packages)
    for name in PACKAGES:
        if name not in found:
            print(f'::warning::{name} was not built and is left out')
    folder = Path(notes).parent
    sums = folder / 'SHA256SUMS'
    sums.write_text(''.join(f'{hashlib.sha256(p.read_bytes()).hexdigest()}  {n}\n' for n, p in found.items()), encoding='utf-8')
    text = Path(notes).read_text(encoding='utf-8').replace(DOWNLOADS, download_table(found, repo, version), 1)
    final = folder / 'final.md'
    final.write_text(text, encoding='utf-8')
    title = (folder / 'title.txt').read_text(encoding='utf-8')
    # gh fills a draft first and shows it only when every file is up; an existing tag is never replaced
    run(['gh', 'release', 'create', version, '--repo', repo, '--target', head, '--title', title, '--notes-file', str(final),
         '--latest', *map(str, found.values()), str(sums)], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = parser.add_subparsers(dest='what', required=True)
    p = sub.add_parser('plan')
    p.add_argument('--out', required=True)
    q = sub.add_parser('publish')
    for name in ('--notes', '--version', '--packages'):
        q.add_argument(name, required=True)
    args = parser.parse_args()
    repo = os.environ.get('GITHUB_REPOSITORY', 'whoismept/OpenUG2')
    if args.what == 'publish':
        publish(args.notes, args.version, args.packages, repo, os.environ.get('GITHUB_SHA') or git('rev-parse', 'HEAD'))
        return
    result = plan(args.out, repo)
    print(result['reason'])
    if os.environ.get('GITHUB_OUTPUT'):
        with open(os.environ['GITHUB_OUTPUT'], 'a', encoding='utf-8') as f:
            f.write(f'release={result["release"]}\nversion={result.get("version", "")}\n')
    if os.environ.get('GITHUB_STEP_SUMMARY'):
        with open(os.environ['GITHUB_STEP_SUMMARY'], 'a', encoding='utf-8') as f:
            f.write(result['reason'] + '\n\n')
            if result['release'] == 'true':
                f.write((Path(args.out) / 'notes.md').read_text(encoding='utf-8'))


if __name__ == '__main__':
    sys.exit(main())
