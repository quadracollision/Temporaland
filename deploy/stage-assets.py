#!/usr/bin/env python3
"""Check or stage the local assets referenced by install.sh without root/network."""
import argparse
import glob
import os
from pathlib import Path
import shlex
import shutil

ROOT = Path(__file__).resolve().parents[1]
IGNORED = {'__pycache__', '.pytest_cache', '.git', 'build'}


def assets():
    text = (ROOT / 'deploy/install.sh').read_text().replace('\\\n', ' ')
    for line in text.splitlines():
        line = line.strip()
        if not line.startswith(('install ', 'cp -a ')):
            continue
        tokens = shlex.split(line)
        sources = [token.replace('$repo_root/',str(ROOT)+'/') for token in tokens if token.startswith('$repo_root/')]
        destination = tokens[-1]
        if not sources or not destination.startswith('/'):
            continue
        mode = 0o644
        if '-m' in tokens:
            mode = int(tokens[tokens.index('-m')+1],8)
        yield sources,destination,mode,line.startswith('cp -a ')


def materialize(destination=None, built=False):
    checked = 0
    for patterns,target,mode,tree in assets():
        sources=[]
        for pattern in patterns:
            relative=Path(pattern).relative_to(ROOT).as_posix()
            generated=relative.startswith('build/') or relative.startswith('apps/fm338/build/') or relative.endswith('.pd_linux')
            if generated and not built:
                continue
            matches=glob.glob(pattern)
            if not matches:
                raise FileNotFoundError('Installer source missing: '+relative)
            sources.extend(Path(match) for match in matches)
        checked+=len(sources)
        if destination is None or not sources:
            continue
        target_path=destination/target.lstrip('/')
        if tree:
            target_path.mkdir(parents=True,exist_ok=True)
            shutil.copytree(sources[0],target_path,dirs_exist_ok=True,
                ignore=lambda folder,names:[name for name in names if name in IGNORED or name.endswith(('.pyc','.o','.so','.jar','.class'))])
        else:
            is_directory=target.endswith('/') or len(sources)>1
            for source in sources:
                path=target_path/source.name if is_directory else target_path
                path.parent.mkdir(parents=True,exist_ok=True)
                shutil.copyfile(source,path)
                path.chmod(mode)
    if destination:
        alias=destination/'usr/local/share/temporaman/figlib-sampler/figlib-sampler.py'
        alias.unlink(missing_ok=True)
        alias.symlink_to('main.py')
    return checked


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root',type=Path,help='Stage files into a disposable root')
    parser.add_argument('--built',action='store_true',help='Also check/copy generated native executables')
    args=parser.parse_args()
    if args.root:
        root=args.root.resolve()
        if root==Path('/') or root==ROOT:
            parser.error('Use a disposable staging directory')
        root.mkdir(parents=True,exist_ok=True)
    else:
        root=None
    count=materialize(root,args.built)
    print(f'Validated {count} installer asset sources'+(f'; staged into {root}' if root else ''))


if __name__=='__main__':
    main()
