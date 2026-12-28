"""Exercise Fcitx on a private bus with either the gesture fixture or Rust core."""
import os
import subprocess
import sys
import time
from contextlib import nullcontext
from importlib import import_module
from pathlib import Path

if not __debug__:
    raise SystemExit('Input tests require Python assertions; remove -O or PYTHONOPTIMIZE')

module = Path.home() / 'libvtfixture.so'
if not module.is_file() or os.environ.get('FCITX_ADDON_DIRS') != str(module.parent):
    raise SystemExit('Use scripts/check-input to create a private test session')

Gio = import_module('gi.repository.Gio')
GLib = import_module('gi.repository.GLib')

bus = Gio.bus_get_sync(Gio.BusType.SESSION)
voice = 'org.fcitx.VoiceType'
frontend = 'org.fcitx.Fcitx5'
ic = 'org.fcitx.Fcitx.InputContext1'


def call(service, path, interface, method, params=None):
    return bus.call_sync(service, path, interface, method, params, None,
                         Gio.DBusCallFlags.NONE, 3000, None).unpack()


def control(method='State'):
    return call(voice, '/VoiceType', voice, method)


def key(sym, release=False, flags=0, code=0):
    return call(frontend, path, ic, 'ProcessKeyEvent', GLib.Variant(
        '(uuubu)', [sym, code, flags, release, 0]))[0]


def tap(sym):
    assert key(sym) and key(sym, True), hex(sym)


def check(count, extra=None):
    assert control() == ('idle',)
    while GLib.MainContext.default().iteration(False):
        pass
    assert commits == ['测试完成'] * count + (extra or []), commits


f8, enter, esc = 0xffc5, 0xff0d, 0xff1b
if sys.argv[1:] == ['--core']:
    from check_core import services
    fixture = services()
else:
    fixture = nullcontext()

with fixture as core, subprocess.Popen([
    'fcitx5', '-D', '--disable=all', '--enable=keyboard,dbus,dbusfrontend,voicetype'
]) as server:
    try:
        subprocess.run(['gdbus', 'wait', '--session', '--timeout', '4', frontend], check=True)
        # Do not enable audio until the private host has loaded our exact module.
        maps = Path(f'/proc/{server.pid}/maps').read_text().splitlines()
        expected = [module]
        if core:
            expected.append(module.with_name('libvoice_type_core.so'))
        for library in expected:
            if not any(line.endswith(' ' + str(library)) for line in maps):
                raise SystemExit(f'Refusing input: Fcitx did not load {library}')
        config = Path(os.environ['XDG_CONFIG_HOME']) / 'fcitx5/conf/voicetype.conf'
        config.write_text('SpeechApiKey=offline-fixture\nHotwords=Rust\nContext=fixture-context\n[Hotkey]\n0=F8\n')
        call(frontend, '/controller', 'org.fcitx.Fcitx.Controller1', 'ReloadAddonConfig',
             GLib.Variant('(s)', ['voicetype']))

        def create(display):
            return call(frontend, '/org/freedesktop/portal/inputmethod',
                        'org.fcitx.Fcitx.InputMethod1', 'CreateInputContext',
                        GLib.Variant('(a(ss))', [[('program', 'test'), ('display', display)]]))[0]

        path = create('a:0')
        other = create('b:0')
        commits = []
        reports = []
        assert call('org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus',
                    'RequestName', GLib.Variant('(su)', [(voice + '.Bar'), 0])) == (1,)
        bus.signal_subscribe(voice, voice, 'Delivered', '/VoiceType', None, Gio.DBusSignalFlags.NONE,
                             lambda *a: reports.append(a[5].unpack()))
        bus.signal_subscribe(frontend, ic, 'CommitString', path, None, Gio.DBusSignalFlags.NONE,
                             lambda *a: commits.append(a[5].unpack()[0]))
        call(frontend, path, ic, 'FocusIn')
        if core:
            core(tap, f8, enter, control, commits, reports)
            raise SystemExit(0)
        blocked = Path(os.environ['XDG_CONFIG_HOME']) / 'no-start'
        blocked.touch()
        if key(f8) or key(f8, True) or control() != ('idle',) or key(ord('x')):
            raise SystemExit('failed start consumed input or left a session active')
        key(ord('x'), True)
        blocked.unlink()
        tap(f8)
        original = config.read_text()

        def reload_config(text):
            config.write_text(text)
            call(frontend, '/controller', 'org.fcitx.Fcitx.Controller1', 'ReloadAddonConfig',
                 GLib.Variant('(s)', ['voicetype']))

        reload_config('AudioDevice=changed\n' + original.replace('0=F8', '0=F9'))
        if control() != ('recording',):
            raise SystemExit('ReloadAddonConfig interrupted dictation')
        assert key(enter) and key(enter, flags=1 << 31) and key(enter, True)
        check(1)
        tap(f8 + 1)
        if control() != ('recording',):
            raise SystemExit('deferred F9 binding was not applied at idle')
        tap(esc)
        reload_config(original)
        assert not key(enter)
        key(enter, True)
        assert key(f8)
        assert key(f8, flags=1 << 31)
        call(frontend, other, ic, 'FocusIn')
        call(frontend, other, ic, 'FocusOut')
        time.sleep(0.35)
        assert key(f8, True)
        check(2)
        assert control('Toggle') == (True,)
        tap(ord('a'))
        check(3)
        tap(f8)
        tap(esc)
        check(3)
        tap(f8)
        tap(f8)
        check(4)
        control('Toggle')
        control('Cancel')
        check(4)
        control('Toggle')
        call(frontend, path, ic, 'SetCapability', GLib.Variant('(t)', [8]))
        check(4)
        assert control('Toggle') == (False,)
        call(frontend, path, ic, 'SetCapability', GLib.Variant('(t)', [2]))
        for count, code in enumerate((10, 0), start=5):
            tap(f8)
            assert key(ord('!'), flags=1, code=code)
            assert key(ord('1'), True, code=code)
            check(count)
            assert not key(ord('!'), flags=1, code=code)
            key(ord('1'), True, code=code)
        tap(f8)
        call(frontend, path, ic, 'FocusOut')
        check(6)
        assert control('Toggle') == (False,)
        call(frontend, path, ic, 'FocusIn')
        action = Path(os.environ['XDG_CONFIG_HOME']) / 'action'
        action.write_text('success')
        tap(f8)
        tap(enter)
        check(7)
        assert reports[-1][:3] == ('原文', '测试完成', 'edited'), reports
        action.write_text('correct-wait')
        for k in (esc, f8):
            tap(f8)
            tap(enter)
            assert control() == ('polishing',)
            tap(enter)
            tap(k)
            check(7, [] if k == esc else ['原文'])
        tap(f8)
        tap(enter)
        assert control() == ('polishing',)
        deadline = time.monotonic() + 7
        while control() == ('polishing',) and time.monotonic() < deadline:
            time.sleep(0.025)
        check(7, ['原文', '原文'])
        assert reports[-2][:3] == ('识别错词', '原文', 'corrected:skipped')
        assert reports[-1][:3] == ('识别错词', '原文', 'corrected:timeout')
        assert 5900 <= reports[-1][3] < 7000, reports[-1]
        action.write_text('fail')
        tap(f8)
        tap(enter)
        check(7, ['原文'] * 3)
        assert reports[-1][2] == 'api'
        for count, (case, reason) in enumerate([('same', 'unchanged'), ('reject', 'rejected')], 4):
            action.write_text(case)
            tap(f8)
            tap(enter)
            check(7, ['原文'] * count)
            assert reports[-1][:3] == ('原文', '原文', reason)
        for count, (case, reason) in enumerate([('raw', 'raw'), ('fail', 'api'), ('same', 'unchanged')], 6):
            action.write_text('correct-' + case)
            tap(f8)
            tap(enter)
            check(7, ['原文'] * count)
            assert reports[-1][:3] == ('识别错词', '原文', 'corrected:' + reason)
        action.write_text('correct-keep')
        tap(f8)
        tap(enter)
        check(7, ['原文'] * 8 + ['识别错词'])
        assert reports[-1][:3] == ('识别错词', '识别错词', 'unchanged')
        assert len(reports) == len(commits)
        print('PASS: tap, hold, repeat, Enter, ordinary key, Esc, panel, focus loss, polish, skip, fallback')
    finally:
        if server.poll() is None:
            try:
                call(frontend, '/controller', 'org.fcitx.Fcitx.Controller1', 'Exit')
            except GLib.Error:
                server.terminate()
