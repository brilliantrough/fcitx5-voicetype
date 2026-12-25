"""Check the offline gate's inputs and keep local VoiceType data out of Git."""
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ENTRIES = ('AGENTS.md', 'DESIGN.md', '.github/workflows/ci.yml', 'CMakeLists.txt', 'Cargo.toml',
           'Cargo.lock', 'bar.cpp', 'barposition.h', 'wordbook.h', 'settingsdialog.h',
           'settingsdialog.cpp', 'fcitx5/voicetype.conf',
           'skin.cpp', 'skin.h', 'skinpicker.cpp', 'skinpicker.h', 'scripts/check-skins.cpp',
           'themes/classic.json', 'themes/jade.json', 'themes/mist.json',
           'scripts/check', 'scripts/check-input', 'scripts/check-input.py',
           'scripts/install', 'scripts/migrate.py', 'scripts/check-install.py', 'voicetype-bar.service',
           'scripts/check_core.py', 'scripts/fixture.cpp', 'scripts/checks/check_assets.py')


def git(*args):
    env = {k: v for k, v in os.environ.items() if not k.startswith('GIT_')}
    return subprocess.check_output(['git', *args], cwd=ROOT, env=env).decode().split('\0')[:-1]


def check():
    required: set[str] = set(ENTRIES)
    for pattern in ('src/**/*.rs', 'fcitx5/*.cpp', 'fcitx5/*.h'):
        required.update(str(p.relative_to(ROOT)) for p in ROOT.glob(pattern))
    missing = {name for name in required if not (ROOT / name).is_file()}
    if missing:
        raise SystemExit(f'请恢复缺失的项目文件：{sorted(missing)}')
    if not (ROOT / '.git').exists():
        print('SKIP: 源码包无 .git，未检查入库状态和敏感文件名')
        return

    indexed = set()
    for record in git('ls-files', '--stage', '-z'):
        meta, name = record.split('\t', 1)
        mode, _, stage = meta.split()
        if stage == '0' and mode in ('100644', '100755'):
            indexed.add(name)
        path = Path(name)
        if (path.name in {'ark.json', 'asr.json', 'corrections.json', 'polish.enabled', '.env'}
                or path.suffix.lower() in {'.wav', '.pcm', '.voicetype'}
                or path.parts[-2:] == ('conf', 'voicetype.conf')):
            raise SystemExit(f'请从 Git 索引移除个人配置或录音，保留本地文件：{name}')
    # ls-files also reports intent-to-add entries, which a commit would omit.
    indexed.difference_update(git('diff', '--ita-invisible-in-index', '--diff-filter=A',
                                  '--name-only', '-z', '--'))
    if required - indexed:
        raise SystemExit(f'请核对并完整 git add 项目文件：{sorted(required - indexed)}')


if __name__ == '__main__':
    check()
