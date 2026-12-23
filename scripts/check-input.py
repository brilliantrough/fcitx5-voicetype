"""Exercise real Fcitx key filtering on a private D-Bus with a deterministic ASR fixture."""
from importlib import import_module
import os
from pathlib import Path
import subprocess
import time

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
with subprocess.Popen(['fcitx5', '-D', '--disable=all',
                       '--enable=keyboard,dbus,dbusfrontend,voicetype']) as server:
    try:
        subprocess.run(['gdbus', 'wait', '--session', '--timeout', '4', frontend], check=True)
        def create(display):
            return call(frontend, '/org/freedesktop/portal/inputmethod',
                        'org.fcitx.Fcitx.InputMethod1', 'CreateInputContext',
                        GLib.Variant('(a(ss))', [[('program', 'test'), ('display', display)]]))[0]

        path = create('a:0')
        other = create('b:0')
        commits = []
        bus.signal_subscribe(frontend, ic, 'CommitString', path, None, Gio.DBusSignalFlags.NONE,
                             lambda *a: commits.append(a[5].unpack()[0]))
        call(frontend, path, ic, 'FocusIn')
        tap(f8)
        assert control() == ('recording',)
        assert key(enter) and key(enter, flags=1 << 31) and key(enter, True)
        check(1)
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
        action.write_text('wait')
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
        time.sleep(5.2)
        check(7, ['原文', '原文'])
        action.write_text('fail')
        tap(f8)
        tap(enter)
        check(7, ['原文'] * 3)
        print('PASS: tap, hold, repeat, Enter, ordinary key, Esc, panel, focus loss, polish, skip, fallback')
    finally:
        if server.poll() is None:
            try:
                call(frontend, '/controller', 'org.fcitx.Fcitx.Controller1', 'Exit')
            except GLib.Error:
                server.terminate()
