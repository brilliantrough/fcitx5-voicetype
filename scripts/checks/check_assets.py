"""Check the offline gate's inputs and keep local VoiceType data out of Git."""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ANCHOR_FILES = ('AGENTS.md', 'README.md', 'DESIGN.md', '.github/workflows/ci.yml',
                'CMakeLists.txt', 'desktop/CMakeLists.txt', 'linux/CMakeLists.txt',
                'windows/CMakeLists.txt', 'Cargo.toml', 'Cargo.lock', 'linux/fcitx5/voicetype.conf',
                'linux/packaging/voicetype-bar.service', 'windows/voicetype.manifest.in', 'windows/voicetype.rc',
                'windows/voicetype.ico', 'windows/packaging/installer.iss',
                'scripts/check', 'scripts/check-input', 'scripts/install', 'scripts/migrate.py',
                'scripts/package-linux.sh', 'scripts/check-win.ps1', 'scripts/install-win.ps1',
                'scripts/package-win.ps1', 'scripts/checks/check_assets.py',
                'scripts/checks/check_architecture.py', 'themes/classic.json',
                'themes/jade.json', 'themes/mist.json')
CPP = ('.c', '.cpp', '.cc', '.h', '.hpp', '.cxx', '.inl')
TRACKED_RULES = {'src': ('.rs',), 'linux': CPP + ('.service', '.conf'), 'include': CPP, 'desktop': CPP, 'cmake': ('.cmake',),
                 'windows': CPP + ('.rc', '.in', '.ps1', '.iss', '.ico'),
                 'tests': CPP + ('.py', '.sh'), 'scripts': CPP + ('.py', '.ps1', '.sh'), 'themes': ('.json',)}


def git(root, *args):
    env = {k: v for k, v in os.environ.items() if not k.startswith('GIT_')}
    return subprocess.check_output(['git', *args], cwd=root, env=env).decode().split('\0')[:-1]


def normalized(path):
    return Path(path).as_posix().casefold()


def check(root):
    if not (root / '.git').exists():
        raise SystemExit('缺少 .git，无法检查索引和敏感文件名')
    required = set(ANCHOR_FILES)
    if (root / 'wordbook.h').exists() or any((root / 'desktop').rglob('wordbook.h')):
        raise SystemExit('请移除旧 wordbook.h')
    for folder, suffixes in TRACKED_RULES.items():
        matches = {p.relative_to(root).as_posix() for p in (root / folder).rglob('*')
                   if p.is_file() and p.suffix.casefold() in suffixes}
        if not matches:
            raise SystemExit(f'缺少目录或源码：{folder}')
        required.update(matches)
    missing = {name for name in required if not (root / name).is_file()}
    if missing:
        raise SystemExit(f'请恢复缺失的项目文件：{sorted(missing)}')
    required = {normalized(name) for name in required}

    indexed = set()
    for record in git(root, 'ls-files', '--stage', '-z'):
        meta, name = record.split('\t', 1)
        mode, _, stage = meta.split()
        if stage == '0' and mode in ('100644', '100755'):
            indexed.add(normalized(name))
        path = Path(normalized(name))
        if (path.name in {'config.json', 'ark.json', 'asr.json', 'corrections.json', 'polish.enabled', '.env'}
                or path.name in {'webdav.json', 'sync_state.json', 'voicetype-sync.json'}
                or path.match('sync-conflict-*.json')
                or path.suffix in {'.wav', '.pcm', '.voicetype'}
                or path.parts[-2:] == ('conf', 'voicetype.conf')):
            raise SystemExit(f'请从 Git 索引移除个人配置或录音，保留本地文件：{name}')
    # ls-files also reports intent-to-add entries, which a commit would omit.
    pending = git(root, 'diff', '--ita-invisible-in-index', '--diff-filter=A', '--name-only', '-z', '--')
    indexed.difference_update(map(normalized, pending))
    if required - indexed:
        raise SystemExit(f'请核对并完整 git add 项目文件：{sorted(required - indexed)}')


def check_temporary_index():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        git(root, 'init', '-q')
        for name in (*ANCHOR_FILES, *(f'{d}/sample{ext[0]}' for d, ext in TRACKED_RULES.items())):
            path = root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        git(root, 'add', '-f', '.')
        check(root)

        def reject(name):
            try:
                check(root)
            except SystemExit as error:
                if name.casefold() not in str(error).casefold():
                    raise
            else:
                raise SystemExit(f'资产检查未拦截：{name}')

        for name in ('Cargo.lock', 'src/sample.rs'):
            (root / name).unlink()
            reject(name.split('/')[0])
            (root / name).touch()
        name = 'windows/extra.cpp'
        (root / name).touch()
        reject(name)
        git(root, 'add', '-N', name)
        reject(name)
        git(root, 'add', name)
        check(root)
        for name in ('windows/Config.JSON', 'conf/voicetype.conf', 'webdav.json', 'sync_state.json',
                     'voicetype-sync.json', 'windows/SYNC-conflict-test.JSON'):
            (root / name).parent.mkdir(exist_ok=True)
            (root / name).touch()
            git(root, 'add', '-f', name)
            reject(name)
            git(root, 'rm', '-qf', name)


if __name__ == '__main__':
    check(ROOT)
    if sys.argv[1:] == ['--self-test']:
        check_temporary_index()
