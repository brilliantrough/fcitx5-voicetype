#!/usr/bin/python3 -I
"""Transfer personal terms, shortcuts and skins without transferring credentials."""
import argparse
import json
import os
import sys
import tempfile
from pathlib import Path

CONFIG = Path(os.getenv('XDG_CONFIG_HOME') or Path.home() / '.config')
VOICE = Path('VoiceType')
ADDON = Path('fcitx5/conf/voicetype.conf')
BAR = VOICE / 'voicetype-bar.conf'
BOOK = VOICE / 'corrections.json'
THEMES = VOICE / 'themes'


def local(name):
    path = CONFIG / name
    if path.resolve() != CONFIG.resolve() / name:
        raise ValueError(f'拒绝经符号链接迁移：{name}')
    return path


def settings(text, bar=False):
    # Reconstruct only portable Fcitx/Qt keys, never copy a whole INI or its comments.
    section = '[]'
    entries = {}
    for line in text.splitlines():
        line = line.strip()
        if line.startswith('['):
            section = line
        key, sep, value = line.partition('=')
        if not sep:
            continue
        if bar:
            if section == '[General]' and key == 'skin':
                entries['skin'] = value
        elif section == '[Hotkey]' and key.isdecimal():
            entries['Hotkey/' + key] = value
        elif section == '[]' and (key == 'Hotwords' or line in ('Hotkey=', 'Hotkey=""') or
                                  (key.startswith('Hotkey/') and key[7:].isdecimal())):
            entries[key] = value
    header = '[General]\n' if bar and entries else ''
    return header + ''.join(f'{key}={value}\n' for key, value in entries.items())


def parse(text):
    try:
        return json.loads(text)
    except json.JSONDecodeError as error:
        raise ValueError(f'JSON 格式有误（第 {error.lineno} 行）') from error


def portable(name, text):
    if name in (ADDON, BAR):
        return settings(text, name == BAR)
    obj = parse(text)
    if name == BOOK:
        if (not isinstance(obj['enabled'], bool) or not isinstance(obj['words'], dict)
                or not all(isinstance(v, str) for v in obj['words'].values())):
            raise ValueError('错词本格式有误')
        obj = {k: obj[k] for k in ('enabled', 'words')}
    elif name.parent != THEMES or name.suffix != '.json' or obj['version'] != 1:
        raise ValueError('迁移文件含未知路径或皮肤版本')
    else:
        fields = ('version', 'name', 'height', 'spacing', 'radius', 'buttonRadius', 'glyph',
                  'waveStyle', 'idle', 'recording', 'busy', 'background', 'border', 'text',
                  'muted', 'accent', 'live', 'ink')
        obj = {k: obj[k] for k in fields}
    return json.dumps(obj, ensure_ascii=False, indent=2) + '\n'


def export():
    files = {}
    for name in [ADDON, BAR, BOOK, *(THEMES / p.name for p in local(THEMES).glob('*.json'))]:
        path = local(name)
        if path.is_file():
            text = portable(name, path.read_text())
            if text:
                files[str(name)] = text
    if not files:
        raise ValueError('没有可迁移的配置')
    return json.dumps(files, ensure_ascii=False, indent=2) + '\n'


def create(path, text):
    path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=path.parent) as tmp:
        stage = Path(tmp) / 'new'
        stage.write_text(text)
        stage.chmod(0o600)
        os.link(stage, path)  # Atomic create, including when another process just saved settings.


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['export', 'import'])
    parser.add_argument('file', type=Path, help='个人配置文件（.voicetype）')
    parser.add_argument('--dry-run', action='store_true')
    args = parser.parse_args()
    if args.file.suffix != '.voicetype' or not CONFIG.is_absolute():
        parser.error('使用 .voicetype 扩展名和绝对的 XDG_CONFIG_HOME')
    if args.action == 'export':
        text = export()
        print(f'导出个人词汇、快捷键和皮肤到 {args.file}，请妥善保管')
        if not args.dry_run:
            create(args.file, text)
        return
    files = parse(args.file.read_text())
    if not isinstance(files, dict) or not files:
        raise ValueError('迁移文件为空或格式有误')
    plan = {}
    for key, text in files.items():
        name = Path(key)
        content = portable(name, text)
        path = local(name)
        if path.exists():
            print('保留已有文件', path)
        elif content:
            print('新增', path)
            plan[path] = content
    if not args.dry_run:
        for path, text in plan.items():
            create(path, text)
        print('请在配置工具中单独填写密钥，重新登录后检查快捷键和皮肤。')


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, TypeError, KeyError, AttributeError) as error:
        sys.exit(f'迁移失败：{error}')
