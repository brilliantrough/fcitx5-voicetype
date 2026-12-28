"""Check repository include boundaries (including inactive branches) and versions."""
import re
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LAYERS = ('include', 'desktop', 'linux', 'windows', 'tests')
# Phase 3: protect literals before stripping comments. Preserve ordinary string
# tokens for quoted header names; a raw string cannot be a header name.
TOKENS = re.compile(r'''R"([^\s()\\]{0,16})\(.*?\)\1"|//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*' ''', re.S | re.X)
CORE = set('''QByteArray QChar QCoreApplication QDateTime QDir QDirIterator QFile QFileDevice
QFileInfo QHash QIODevice QJsonArray QJsonDocument QJsonObject QJsonParseError QJsonValue QList
QMap QMetaType QObject QPair QRegularExpression QSaveFile QSet QSettings QStandardPaths
QString QStringList QStringView QTextStream QUrl QVariant QVector QtGlobal'''.lower().split())
WIN32_HEADERS = {
    'windows.h', 'dwmapi.h', 'mmdeviceapi.h', 'uiautomation.h', 'aclapi.h', 'shellscalingapi.h',
    'functiondiscoverykeys_devpkey.h', 'wrl/client.h', 'objbase.h', 'ole2.h', 'shellapi.h', 'winuser.h',
}


def includes(source):
    def strip(token):
        value = token[0]
        if value.startswith('/'):
            return ' '
        return 'literal' if value.startswith('R"') else value

    source = re.sub(r'\\[ \t]*\n', '', source.lstrip('\ufeff'))
    for line in TOKENS.sub(strip, source).splitlines():
        directive = re.match(r'\s*(?:#|%:)\s*include\b(.*)', line)
        if directive:
            name = re.fullmatch(r'\s*(?:"([^"\n]+)"|<([^>\n]+)>)\s*', directive[1])
            if not name:
                raise ValueError(f'unsupported include: {line}')
            yield (name[1] or name[2]).replace('\\', '/')


def check_header(root, src, name, headers):
    file = src.relative_to(root).as_posix()
    if '..' in name.split('/') or Path(name).is_absolute() or ':' in name:
        raise ValueError('non-local path: ' + name)
    key = Path(name).as_posix().casefold()
    if file.startswith('include/') and key not in {'cstddef', 'cstdint', 'stddef.h', 'stdint.h'}:
        raise ValueError('C ABI: ' + name)
    # Resolve local and exported roots, even when building the other host.
    targets = {key}
    for base in (src.parent, root, root / 'include', root / 'desktop', root / 'windows'):
        path = (base / name).resolve()
        if path.is_file():
            targets.add(path.relative_to(root).as_posix().casefold())
    if '/' not in key:
        targets.update(headers.get(key, ()))
    qt = key.startswith('q') and key not in headers
    fcitx = key.startswith('fcitx') and 'desktop/config/fcitx_ini.h' not in targets
    if file.startswith('desktop/') and (fcitx or any(t.startswith(('windows/', 'linux/')) for t in targets)):
        raise ValueError('desktop -> host: ' + name)
    if file.startswith('desktop/config/') and ((qt and key not in CORE and not key.startswith('qtcore/'))
            or any(t.startswith(('desktop/ui/', 'desktop/settings/', 'desktop/updater/', 'desktop/sync/')) for t in targets)):
        raise ValueError('config -> UI: ' + name)
    if file.startswith('windows/') and (fcitx or any(t.startswith(('linux/', 'desktop/config/fcitx_ini.h')) for t in targets)):
        raise ValueError('windows -> linux: ' + name)
    if file.startswith('linux/') and (key in WIN32_HEADERS or any(t.startswith('windows/') for t in targets)):
        raise ValueError('linux -> windows: ' + name)
    if file.startswith('linux/fcitx5/') and (qt or any(t.startswith('desktop/') for t in targets)):
        raise ValueError('plugin -> Qt: ' + name)


def check(root):
    sources = [p for layer in LAYERS for p in (root / layer).rglob('*')
               if p.suffix.lower() in {'.cpp', '.h', '.hpp', '.cc', '.c', '.cxx', '.inl'}]
    headers = {}
    for path in sources:
        headers.setdefault(path.name.casefold(), set()).add(path.relative_to(root).as_posix().casefold())
    for path in sources:
        try:
            for name in includes(path.read_text(encoding='utf-8')):
                check_header(root, path, name, headers)
        except ValueError as error:
            raise ValueError(f'{path.relative_to(root)}: {error}') from error
    versions = []
    for filename, pattern in [('Cargo.toml', r'^version\s*=\s*"([\d.]+)"'),
                              ('CMakeLists.txt', r'project\(fcitx5-voicetype\s+VERSION\s+([\d.]+)'),
                              ('windows/packaging/installer.iss', r'^\s*#define\s+AppVersion\s+"([\d.]+)"')]:
        match = re.search(pattern, (root / filename).read_text(encoding='utf-8'), re.M)
        if not match:
            raise ValueError('missing version: ' + filename)
        versions.append(match[1])
    if len(set(versions)) != 1:
        raise ValueError(f'version mismatch: {versions}')
    manifest = ET.parse(root / 'windows/voicetype.manifest.in')  # noqa: S314 - repository template
    identity = manifest.find('{*}assemblyIdentity')
    updater = (root / 'desktop/updater/updater.cpp').read_text(encoding='utf-8')
    if (identity is None or identity.get('version') != '@PROJECT_VERSION@.0'
            or re.search(r'#\s*define\s+VOICETYPE_VERSION', updater)):
        raise ValueError('expected generated version')


def self_test(root):
    files = {'Cargo.toml': 'version = "1.0.0"', 'CMakeLists.txt': 'project(fcitx5-voicetype VERSION 1.0.0)',
             'windows/packaging/installer.iss': '#define AppVersion "1.0.0"',
             'windows/voicetype.manifest.in': '<assembly><assemblyIdentity version="@PROJECT_VERSION@.0"/></assembly>',
             'desktop/sync/sync_model.h': '#include <QString>', 'desktop/updater/updater.cpp': '', 'windows/win_secfile.h': '', 'linux/bar/bar.h': '',
             'include/voicetype/core_api.h': '#include <cstdint>', 'linux/fcitx5/test.cpp': '',
             'desktop/config/test.cpp': '/*\n#include <QWidget>\n*/\nR"tag(\n#include <QWidget>\n)tag"\n#include <QString>'}
    for name, body in files.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(body, encoding='utf-8')
    check(root)
    for name, body in [('desktop/config/test.cpp', '#include <QWidget>'),
                       ('desktop/config/test.cpp', '# include <QtWidgets/QDialog>'),
                       ('desktop/config/test.cpp', '#include <qwidget.h>'),
                       ('desktop/config/test.cpp', '#include "sync/sync_model.h"'),
                       ('desktop/config/test.cpp', '#include "./win_secfile.h"'),
                       ('desktop/updater/updater.cpp', '#include <fcitx-utils/dbus.h>'),
                       ('desktop/updater/updater.cpp', '#include "linux/bar/bar.h"'),
                       ('desktop/updater/updater.cpp', '#include "windows/win_secfile.h"'),
                       ('windows/voicetype.manifest.in', '<assembly><assemblyIdentity version="1.0.0.0"/></assembly>'),
                       ('desktop/config/test.cpp', '#inc\\\nlude/**/ <QWidget>'),
                       ('desktop/updater/updater.cpp', '#include "win_secfile.h"'),
                       ('desktop/config/test.cpp', '#include HEADER_MACRO'),
                       ('desktop/updater/updater.cpp', '#include "../../linux/bar/bar.h"'),
                       ('windows/win_secfile.h', '#include <fcitx/core.h>'),
                       ('windows/win_secfile.h', '#include "bar.h"'),
                       ('linux/bar/bar.h', '#include <windows.h>'),
                       ('linux/bar/bar.h', '#include <WRL/client.h>'),
                       ('linux/bar/bar.h', '#include "win_secfile.h"'),
                       ('linux/bar/bar.h', '#include "windows/win_secfile.h"'),
                       ('linux/fcitx5/test.cpp', '#include <QString>'),
                       ('include/voicetype/core_api.h', '#include <vector>'),
                       ('desktop/updater/updater.cpp', '#define VOICETYPE_VERSION "1.0.0"'),
                       ('Cargo.toml', 'version = "2.0.0"')]:
        (root / name).write_text(body, encoding='utf-8')
        try:
            check(root)
        except ValueError:
            pass
        else:
            raise SystemExit(f'guard missed {name}: {body}')
        (root / name).write_text(files[name], encoding='utf-8')


if __name__ == '__main__':
    if sys.argv[1:] == ['--self-test']:
        with tempfile.TemporaryDirectory() as tmp:
            self_test(Path(tmp).resolve())
    try:
        check(ROOT)
    except ValueError as failure:
        raise SystemExit(f'FAIL: {failure}') from failure
