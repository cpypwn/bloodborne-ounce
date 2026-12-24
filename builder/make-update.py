#!/usr/bin/env python3
"""builder/make-update.py [--notes FILE] [BASE...]: the files the launcher's updater reads, for the
kit make-kit.py last made: build/release/update.txt and a patch from each BASE, an earlier version's
folder from make-kit.py (build/release/bloodborne-ounce-base-VERSION). Every release needs its
update.txt, with or without patches. FILE: what changed, a line each.

A patch holds the port's changed code and how far the rest moved, never game code. It works only
between versions with the same game library; from any other, players run the new builder."""
import argparse
import hashlib
import os
import re
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RELEASE = ROOT / 'build/release'
PREFIX = 'bloodborne-ounce-base-'


def digest(data):
    return hashlib.sha256(data).hexdigest()


class Base:
    """One version's app without an icon, and where the game's parts are in it."""
    def __init__(self, folder):
        self.version = folder.name.removeprefix(PREFIX)
        self.nro = folder / 'app.nro'
        data = self.nro.read_bytes()
        size = struct.unpack_from('<I', data, 0x18)[0]
        self.code, assets = data[:size], data[size:]
        self.nacp, self.romfs = (assets[at:at + n] for at, n in struct.iter_unpack('<QQ', assets[24:56]))
        build_id = self.code[0x40:0x54]
        self.ids = [m.start() for m in re.finditer(re.escape(build_id), self.code)]
        self.masked = self.code.replace(build_id, bytes(20))
        self.library = (folder / 'obj.sha256').read_text()
        self.game = {}
        for line in (folder / 'game.txt').read_text().splitlines():
            at, n, name = line.split(' ', 2)
            self.game[name] = (int(at), int(n))


def patch(tool, old, new, work):
    if old.library != new.library:
        return None
    if {k: v[1] for k, v in old.game.items()} != {k: v[1] for k, v in new.game.items()}:
        sys.exit(f'{old.version}: the same game library, but other parts of it')
    (work / 'old').write_bytes(old.masked)
    (work / 'new').write_bytes(new.code)
    (work / 'game').write_text(''.join(f'{at} {old.game[k][0]} {n}\n' for k, (at, n) in new.game.items()))
    done = subprocess.run([tool, 'diff', work / 'old', work / 'new', work / 'game', work / 'out'], check=True,
                          capture_output=True, text=True).stdout.strip()
    streams = [(work / f'out.{s}').read_bytes() for s in ('ops', 'changes', 'literal')]
    romfs = b'' if old.romfs == new.romfs else new.romfs
    raw = struct.pack('<7I64s64sII64s3I', len(old.code), len(new.code), len(old.ids),
                      *(old.ids + [0] * 4)[:4], digest(old.masked).encode(), digest(new.code).encode(),
                      len(new.nacp), len(romfs), digest(new.romfs).encode(), *map(len, streams))
    raw += new.nacp + romfs + b''.join(streams)
    out = RELEASE / f'bloodborne-ounce-update-{old.version}-to-{new.version}.bin'
    out.write_bytes(b'BBOUPDT1' + struct.pack('<I', len(raw)) + zlib.compress(raw, 9))
    # As the console does it, the result is the new version byte for byte.
    subprocess.run([tool, 'apply', old.nro, out, work / 'made.nro'], check=True)
    if (work / 'made.nro').read_bytes() != new.nro.read_bytes():
        sys.exit(f'{out.name} does not give {new.version}')
    print(f'{out.name}: {out.stat().st_size / 1e6:.1f} MB; {done}')
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--notes', type=Path)
    ap.add_argument('bases', nargs='*', type=Path, metavar='BASE')
    args = ap.parse_args()
    label = (ROOT / 'build/runner/bloodborne-ounce.nacp').read_bytes()[0x3060:0x3070].split(b'\0')[0].decode()
    folder = RELEASE / f'{PREFIX}{label}'
    if not re.fullmatch(r'\d+\.\d+\.\d+', label) or not folder.is_dir():
        sys.exit(f'no {folder.name}: run builder/make-kit.py on a build with BB_LABEL=X.Y.Z first')
    new = Base(folder)
    lines = [f'version = {label}']
    if args.notes:
        lines += [f'note = {n.strip()}' for n in args.notes.read_text().splitlines() if n.strip()]
    with tempfile.TemporaryDirectory() as tmp:
        tool = Path(tmp) / 'update-tool'
        subprocess.run([os.environ.get('CC', 'cc'), '-O2', '-o', tool, ROOT / 'builder/update-tool.c',
                        ROOT / 'runner/update/bb_update.c', ROOT / 'runner/runtime/src/runtime_sha256.c', '-lz'],
                       check=True)
        for path in args.bases:
            old = Base(path.resolve())
            out = patch(tool, old, new, Path(tmp))
            if not out:
                print(f'{old.version}: another game library, so it needs the builder')
                continue
            data = out.read_bytes()
            ids = ','.join(map(str, old.ids))
            lines.append(f'patch = {old.version} {len(old.code)} {digest(old.masked)} {ids} {out.name} '
                         f'{len(data)} {digest(data)}')
    (RELEASE / 'update.txt').write_text('\n'.join(lines) + '\n')
    print(RELEASE / 'update.txt')


if __name__ == '__main__':
    main()
