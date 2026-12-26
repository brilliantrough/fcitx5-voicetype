"""Check the offline gate's inputs and keep local VoiceType data out of Git."""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ENTRIES = ('AGENTS.md', 'DESIGN.md', '.github/workflows/ci.yml', 'CMakeLists.txt', 'Cargo.toml',
           'Cargo.lock', 'bar.cpp', 'barposition.h', 'wordbook.h', 'settingsdialog.h',
           'settingsdialog.cpp', 'updater.h', 'updater.cpp', 'fcitx5/voicetype.conf',
           'skin.cpp', 'skin.h', 'skinpicker.cpp', 'skinpicker.h', 'scripts/check-skins.cpp',
           'themes/classic.json', 'themes/jade.json', 'themes/mist.json',
           'scripts/check', 'scripts/check-input', 'scripts/check-input.py',
           'scripts/install', 'scripts/package-linux.sh', 'scripts/migrate.py', 'scripts/check-install.py', 'voicetype-bar.service',
           'scripts/check_core.py', 'scripts/fixture.cpp', 'scripts/checks/check_assets.py',
           'scripts/check_win_core.py', 'scripts/check_win_desktop.py', 'scripts/check-win.ps1',
           'scripts/install-win.ps1', 'scripts/package-win.ps1', 'windows/check_win_session.cpp',
           'windows/main.cpp', 'windows/voicetype.manifest', 'windows/voicetype.rc',
           'windows/voicetype.ico', 'windows/packaging/installer.iss',
           *(f'windows/{name}.{ext}' for name in ('session_controller', 'win_focus', 'win_hotkey',
                                                 'win_injector', 'win_secfile', 'win_bar',
                                                 'win_preview') for ext in ('h', 'cpp')))


def git(root, *args):
    env = {k: v for k, v in os.environ.items() if not k.startswith('GIT_')}
    return subprocess.check_output(['git', *args], cwd=root, env=env).decode().split('\0')[:-1]


def normalized(path):
    return Path(path).as_posix().casefold()


def check(root):
    if not (root / '.git').exists():
        raise SystemExit('缺少 .git，无法检查索引和敏感文件名')
    required: set[str] = set(ENTRIES)
    for folder, suffixes in [('src', {'.rs'}), ('fcitx5', {'.cpp', '.h'}),
                             ('windows', {'.cpp', '.h', '.hpp', '.rc', '.manifest', '.ps1', '.iss', '.ico'})]:
        required.update(p.relative_to(root).as_posix() for p in (root / folder).rglob('*')
                        if p.suffix.casefold() in suffixes)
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
        for name in ENTRIES:
            path = root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        git(root, 'add', '-f', '.')
        check(root)
        for name in ('windows/extra.cpp', 'windows/Config.JSON'):
            (root / name).touch()
            if name.endswith('.JSON'):
                git(root, 'add', '-f', name)
            try:
                check(root)
            except SystemExit as error:
                if name.casefold() not in str(error).casefold():
                    raise
            else:
                raise SystemExit(f'资产检查未拦截：{name}')
            (root / name).unlink()


if __name__ == '__main__':
    check(ROOT)
    if sys.argv[1:] == ['--self-test']:
        check_temporary_index()
