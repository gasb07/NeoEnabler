#!/usr/bin/env python3
"""Writes recent-patches.txt, the list behind the "Patch updates" bar of the panel, from the history of xml/.

One line per game, newest first, with tab separated fields: date (when the entries were written, not merged), "game" (its first patches) or "patch" (new entries of
a game that already had some), title IDs (comma separated) and title. A commit that only fixes or renames entries, or
moves a game to another file, adds nothing. Needs the full history (fetch-depth: 0).

recent-icons/<first title ID>.jpg is the icon of each game. NeoEnabler downloads it with the list, for games that are
not installed. A game without one is listed with its first letter.

Usage: gen_recent.py [output file]"""
import re
import subprocess
import sys
import urllib.request
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MAX_GAMES = 12
ICONS = ROOT / 'recent-icons'
MAX_ICON = 64 * 1024   # RECENT_ICON_MAX in src/patch_sync.h
STORE = 'https://store.playstation.com/store/api/chihiro/00_09_000/titlecontainer/{}/999/{}_00/image?w=128&h=128'


def git(*args):
    return subprocess.run(['git', '-C', str(ROOT), *args], check=True, capture_output=True).stdout


def blobs(names):
    """{name: content} of commit:path names, read by one git process."""
    data = subprocess.run(['git', '-C', str(ROOT), 'cat-file', '--batch'], check=True, capture_output=True,
                          input=''.join(n + '\n' for n in names).encode()).stdout
    out, at = {}, 0
    for name in names:
        end = data.index(b'\n', at)
        if data[at:end].endswith(b' missing'):
            out[name] = b''
            at = end + 1
            continue
        size = int(data[at:end].split()[-1])
        out[name] = data[end + 1:end + 1 + size]
        at = end + 1 + size + 1
    return out


def clean(text):
    return ' '.join((text or '').split())


def parse(data):
    """(title IDs, [(title, entry name)]) of one patch file; None when it is not valid XML."""
    try:
        root = ET.fromstring(data)
    except ET.ParseError:
        return None
    ids = [clean(i.text) for i in root.iter('ID') if clean(i.text)]
    entries = [(clean(m.get('Title')), clean(m.get('Name'))) for m in root.iter('Metadata')]
    return ids, [e for e in entries if e[1]]


def title(parsed):
    """Game title of a file, without the "(CUSA00000)" of a file made for one region."""
    return re.sub(r' *\(CUSA\d{5}\)', '', parsed[1][0][0]) if parsed[1] else ''


def title_key(parsed):
    """Title used to compare games: without a note in parentheses at the end, such as the regions of the file."""
    return re.sub(r' *\([^()]*\)$', '', title(parsed)).casefold()


def same_game(files, game):
    """The files that share a title ID or the title with game."""
    ids, name = set(game[0]), title_key(game)
    return [f for f in files.values() if ids & set(f[0]) or (name and title_key(f) == name)]


def names(files, game):
    """Entry names of every file of the same game."""
    return {n for f in same_game(files, game) for _, n in f[1]}


def update_icons(ids):
    """Downloads the missing icons and removes those of games that left the list."""
    ICONS.mkdir(exist_ok=True)
    for old in ICONS.glob('*.jpg'):
        if old.stem not in ids:
            old.unlink()
    for tid in ids:
        icon = ICONS / f'{tid}.jpg'
        for country in ('US/en', 'GB/en', 'JP/ja', 'HK/en'):
            if icon.exists():
                break
            try:
                with urllib.request.urlopen(STORE.format(country, tid), timeout=15) as r:
                    data = r.read(MAX_ICON + 1)
            except OSError:
                continue
            if data.startswith(b'\xff\xd8\xff') and len(data) <= MAX_ICON:
                icon.write_bytes(data)
        if not icon.exists():
            print(f'{tid}: no icon')


def written(merge, path, added, date):
    """Date of the last commit brought by a merge that added one of these entries to the file; else the merge date."""
    log = git('log', '--no-merges', '--format=%H %as', f'{merge}^1..{merge}', '--', path).decode().split('\n')
    commits = [line.split() for line in log if line]
    content = blobs([f'{c}{parent}:{path}' for c, _ in commits for parent in ('', '^')])
    dates = []
    for c, day in commits:
        new, old = ({n for _, n in (parse(content[f'{c}{parent}:{path}']) or ((), ()))[1]} for parent in ('', '^'))
        if (new - old) & added:
            dates.append(day)
    return max(dates, default=date)


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'recent-patches.txt'
    files, events = {}, []
    log = git('log', '--first-parent', '-m', '--reverse', '--no-renames', '--name-status', '--format=@%H %as %P', '--', 'xml')
    commits, merges = [], set()
    for line in log.decode().splitlines():
        if line.startswith('@'):
            commit, date, *parents = line[1:].split()
            if len(parents) > 1:
                merges.add(commit)
            commits.append((commit, date, []))
        elif line.strip():
            status, path = line.split('\t', 1)
            if path.endswith('.xml'):
                commits[-1][2].append((status, path))
    content = blobs([f'{c}:{path}' for c, _, changes in commits for status, path in changes if status != 'D'])
    for commit, date, changes in commits:
        before, touched = dict(files), []
        for status, path in changes:
            if status == 'D':
                files.pop(path, None)
                continue
            parsed = parse(content[f'{commit}:{path}'])
            if parsed:                 # a broken file keeps its previous state
                files[path] = parsed
                touched.append(path)
        for path in touched:
            game = files[path]
            old, new = names(before, game), names(files, game)
            kind = 'game' if not old else 'patch'
            if len(new) > len(old):    # the same number of entries under other names is a rename
                day = written(commit, path, new - old, date) if commit in merges else date
                events.append((day, kind, game, new - old))
    events.sort(key=lambda e: e[0])
    lines, seen = [], set()
    for date, kind, game, added in reversed(events):
        current = same_game(files, game)
        all_ids = [i for f in current for i in f[0]]
        if not current or seen & set(all_ids):
            continue
        same_day = [e for e in events if e[0] == date and set(e[2][0]) & set(all_ids)]
        kind = 'game' if any(e[1] == 'game' for e in same_day) else kind
        added = set().union(*(e[3] for e in same_day))
        if not added & {n for f in current for _, n in f[1]}:   # added and removed again
            continue
        seen |= set(all_ids)
        lines.append('\t'.join((date, kind, ','.join(dict.fromkeys(all_ids)), min(map(title, current), key=len))))
        if len(lines) == MAX_GAMES:
            break
    text = '\n'.join(lines) + '\n' if lines else ''
    out.write_text(text, encoding='utf-8', newline='\n')
    if len(sys.argv) < 2:
        update_icons([line.split('\t')[2][:9] for line in lines])
    print(f'{out.name}: {len(lines)} games')


if __name__ == '__main__':
    main()
