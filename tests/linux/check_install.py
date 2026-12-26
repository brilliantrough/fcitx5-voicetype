"""Exercise the actual installer in a temporary tree, without sudo or desktop access."""
import contextlib
import io
import json
import subprocess
import sys
import tempfile
import unittest
from argparse import Namespace
from importlib.machinery import SourceFileLoader
from pathlib import Path
from types import ModuleType
from typing import Any
from unittest.mock import Mock

SCRIPTS = Path(__file__).resolve().parents[2] / 'scripts'


class InstallTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)

    def test_deploy(self):
        mod: Any = ModuleType('install')
        mod.__file__ = str(SCRIPTS / 'install')
        SourceFileLoader('install', mod.__file__).exec_module(mod)
        mod.STATE = self.root
        mod.FILES = {k: self.root / k for k in mod.FILES}
        files = {'plugin': (mod.BUILD / 'libvoicetype.so').read_bytes(),
                 'addon': (mod.ROOT / 'linux/fcitx5/voicetype.conf').read_bytes(),
                 'bar': (mod.BUILD / 'voicetype-bar').read_bytes(), 'unit': (mod.ROOT / 'linux/packaging' / mod.UNIT).read_bytes()}
        mod.build = lambda bar: {k: v for k, v in files.items() if bar or k in ('plugin', 'addon')}
        mod.sudo = lambda *cmd, **kw: None if cmd == ('-v',) else subprocess.run(cmd, check=True, **kw)
        mod.loaded = Mock(return_value=[True])
        mod.check_kwin = Mock()
        mod.sp = Mock()
        for pid in (None, '456'):
            mod.owner = lambda name, pid=pid: '123' if name == mod.FCITX else pid
            with self.assertRaisesRegex(ValueError, '无法确认'):
                mod.restart()
        mod.sp.run.assert_not_called()
        mod.sp = subprocess
        mod.idle = Mock()
        mod.restart = Mock()
        mod.matches = lambda installed: installed == mod.FILES['plugin'].exists()
        mod.bar_matches = Mock(return_value=True)
        state = [False, False]
        mod.bar_state = lambda: tuple(state)

        def service(action, *args):
            if action in ('enable', 'disable'):
                state[0] = action == 'enable'
            elif action in ('restart', 'stop'):
                state[1] = action == 'restart'

        mod.service = service

        def run(action='install', dry=False, auto=False, plugin_only=False):
            with contextlib.redirect_stdout(io.StringIO()):
                mod.deploy(Namespace(action=action, yes=True, dry_run=dry, autostart=auto, no_bar=plugin_only))

        run(dry=True)
        self.assertEqual(list(self.root.iterdir()), [])
        mod.idle.side_effect = ValueError('busy')
        with self.assertRaisesRegex(ValueError, 'busy'):
            run()
        self.assertEqual(list(self.root.iterdir()), [])
        mod.idle.side_effect = None
        run(auto=True)
        self.assertEqual(state, [True, True])
        for k, path in mod.FILES.items():
            self.assertEqual(path.read_bytes(), files[k])
        backup = self.root / 'last.zip'
        stamp = backup.stat().st_ino
        run()
        self.assertEqual(backup.stat().st_ino, stamp)
        mod.restart.assert_called_once()
        old = files['plugin']
        files['plugin'] = b'upgrade'
        replace = mod.replace
        mod.replace = Mock(side_effect=OSError('interrupted'))
        with self.assertRaisesRegex(OSError, 'interrupted'):
            run(plugin_only=True)
        mod.replace = replace
        run('rollback')
        self.assertEqual(backup.stat().st_ino, stamp)
        run(plugin_only=True)
        self.assertEqual(mod.FILES['plugin'].read_bytes(), b'upgrade')
        run('rollback')
        self.assertEqual(mod.FILES['plugin'].read_bytes(), old)
        self.assertEqual(state, [True, True])
        files.update(plugin=old, bar=b'new bar')
        mod.service = Mock(side_effect=OSError('restart interrupted'))
        for action in ('install', 'rollback'):
            with self.assertRaisesRegex(OSError, 'restart interrupted'):
                run(action)
        mod.bar_matches.side_effect = [False, True]
        mod.service = Mock(side_effect=service)
        run('rollback')
        mod.service.assert_called_once_with('restart', mod.UNIT)
        mod.bar_matches.side_effect = None
        mod.FILES['unit'].write_bytes(b'custom')
        with self.assertRaisesRegex(ValueError, '外部修改'):
            run('uninstall')
        mod.FILES['unit'].write_bytes(files['unit'])
        run('uninstall')
        self.assertEqual(state, [False, False])
        self.assertFalse(any(p.exists() for p in mod.FILES.values()))
        run('rollback')
        self.assertEqual(state, [True, True])
        self.assertEqual(mod.FILES['plugin'].read_bytes(), old)

        # Auto-detection must not trigger inside the source repo, only beside prebuilt files
        self.assertIsNone(mod.bundled_dir())

        # Offline prebuilt bundle mode (--from-dir & auto-detect) + --gui-elevate
        bundle_dir = self.root / 'bundle'
        bundle_dir.mkdir()
        (bundle_dir / 'libvoicetype.so').write_bytes(old)
        (bundle_dir / 'voicetype.conf').write_bytes(files['addon'])
        (bundle_dir / 'voicetype-bar').write_bytes(b'bar-v2')
        (bundle_dir / 'voicetype-bar.service').write_bytes(files['unit'])
        orig_file = mod.__file__
        try:
            mod.__file__ = str(bundle_dir / 'install')
            self.assertEqual(mod.bundled_dir(), bundle_dir)
        finally:
            mod.__file__ = orig_file
        mod.elevate_plugin = Mock()
        mod.sudo = Mock()
        with contextlib.redirect_stdout(io.StringIO()):
            mod.deploy(Namespace(action='install', yes=True, dry_run=False, autostart=False,
                                 no_bar=False, from_dir=str(bundle_dir), gui_elevate=True))
        self.assertEqual(mod.FILES['bar'].read_bytes(), b'bar-v2')
        mod.elevate_plugin.assert_not_called()
        mod.sudo.assert_not_called()

        (bundle_dir / 'libvoicetype.so').write_bytes(b'plugin-v2')
        (bundle_dir / 'voicetype-bar').write_bytes(b'bar-v3')
        mod.elevate_plugin = Mock(side_effect=subprocess.CalledProcessError(126, ['pkexec']))
        with self.assertRaises(subprocess.CalledProcessError), contextlib.redirect_stdout(io.StringIO()):
            mod.deploy(Namespace(action='install', yes=True, dry_run=False, autostart=False,
                                 no_bar=False, from_dir=str(bundle_dir), gui_elevate=True))
        self.assertFalse((self.root / 'pending.zip').exists())
        self.assertEqual(mod.FILES['plugin'].read_bytes(), old)
        self.assertEqual(mod.FILES['bar'].read_bytes(), b'bar-v2')

        mod.elevate_plugin = Mock(side_effect=lambda p, d: p.write_bytes(d))
        with contextlib.redirect_stdout(io.StringIO()):
            mod.deploy(Namespace(action='install', yes=True, dry_run=False, autostart=False,
                                 no_bar=False, from_dir=str(bundle_dir), gui_elevate=True))
        self.assertEqual(mod.FILES['plugin'].read_bytes(), b'plugin-v2')
        self.assertEqual(mod.FILES['bar'].read_bytes(), b'bar-v3')
        mod.elevate_plugin.assert_called_once()
        mod.sudo.assert_not_called()

        # Symlink inside offline bundle must be rejected
        sym_bundle = self.root / 'sym-bundle'
        sym_bundle.mkdir()
        (sym_bundle / 'libvoicetype.so').symlink_to(bundle_dir / 'libvoicetype.so')
        (sym_bundle / 'voicetype.conf').write_bytes(files['addon'])
        (sym_bundle / 'voicetype-bar').write_bytes(b'bar-v2')
        (sym_bundle / 'voicetype-bar.service').write_bytes(files['unit'])
        with self.assertRaisesRegex(ValueError, '缺少有效文件'):
            mod.load_bundle(sym_bundle, True)

    def test_migrate(self):
        src, dst, bundle = (self.root / name for name in ('src', 'dst', 'personal.voicetype'))
        ini = Path('fcitx5/conf/voicetype.conf')
        (src / ini).parent.mkdir(parents=True)
        (src / ini).write_text('ArkApiKey=SECRET\nSpeechApiKey=SECRET\nHotwords=蓝图\n[Hotkey]\n0=F8\n')
        voice = src / 'VoiceType'
        (voice / 'themes').mkdir(parents=True)
        (voice / 'ark.json').write_text('SECRET')
        (voice / 'polish.enabled').touch()
        (voice / 'corrections.json').write_text('{"enabled":true,"words":{"甲":"乙"}}')
        (voice / 'voicetype-bar.conf').write_text('[General]\nskin=user/test.json\nscreen=SECRET\n')
        theme = voice / 'themes/test.json'
        theme.write_bytes((SCRIPTS.parent / 'themes/mist.json').read_bytes())

        def run(action, config, *flags, ok=True):
            result = subprocess.run([sys.executable, '-I', SCRIPTS / 'migrate.py', action, bundle, *flags],
                                    env={'XDG_CONFIG_HOME': str(config)}, capture_output=True, text=True, check=False)
            self.assertEqual(result.returncode == 0, ok, result.stderr)

        run('export', src)
        self.assertNotIn('SECRET', bundle.read_text())
        self.assertEqual(bundle.stat().st_mode & 0o777, 0o600)
        run('export', src, ok=False)
        run('import', dst, '--dry-run')
        self.assertFalse(dst.exists())
        run('import', dst)
        self.assertEqual((dst / ini).read_text(), 'Hotwords=蓝图\nHotkey/0=F8\n')
        self.assertTrue((dst / 'VoiceType/themes/test.json').exists())
        self.assertIn('skin=user/test.json', (dst / 'VoiceType/voicetype-bar.conf').read_text())
        self.assertIn('乙', (dst / 'VoiceType/corrections.json').read_text())
        self.assertFalse((dst / 'VoiceType/polish.enabled').exists())
        (dst / ini).write_text('SpeechApiKey=KEEP')
        run('import', dst)
        self.assertEqual((dst / ini).read_text(), 'SpeechApiKey=KEEP')
        link = self.root / 'linked/VoiceType'
        link.parent.mkdir()
        link.symlink_to(voice)
        run('import', link.parent, ok=False)
        self.assertFalse((link.parent / ini).exists())
        bundle.write_text(json.dumps({'VoiceType/themes/../../../escaped.json': theme.read_text()}))
        run('import', dst, ok=False)
        self.assertFalse((self.root / 'escaped.json').exists())
        for key, expected in [('Hotkey=', 'Hotkey='), ('Hotkey=""', 'Hotkey=""'),
                              ('Hotkey/0=F8', 'Hotkey/0=F8'),
                              ('[Hotkey]\n0=F8\n1=F10\n[]\nHotwords=Rust\nHotkey/1=F9',
                               'Hotkey/0=F8\nHotkey/1=F9\nHotwords=Rust')]:
            bundle.unlink()
            (src / ini).write_text('  ' + key + '\n')
            (dst / ini).unlink()
            run('export', src)
            run('import', dst)
            self.assertEqual((dst / ini).read_text().strip(), expected)


if __name__ == '__main__':
    unittest.main()
