"""Session 1 real-desktop loopback verification for voicetype-win-fixture.exe.

Must run inside an unlocked interactive Windows desktop session (Session 1).
Uses 127.0.0.1 loopback ASR/Polish servers and an isolated vt-offline-* config dir;
never touches user config or makes paid API calls.
"""
import ctypes
from ctypes import wintypes
import json
import os
import struct
import subprocess
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from websockets.sync.server import serve

SAMPLE_TEXT = '测试VoiceType🚀128（括号）'
POLISHED_TEXT = '润色结果不应上屏'


def require(cond, msg):
    if not cond:
        raise AssertionError(msg)


def asr_frame(text, last):
    body = json.dumps({'result': {'text': text if last else 'draft'}}).encode('utf-8')
    return struct.pack('>BBBBI', 0x11, 0x92 if last else 0x90, 0x10, 0, len(body)) + body


def pipe_request(payload, timeout=5.0):
    path = r'\\.\pipe\VoiceType.Win.Fixture'
    deadline = time.monotonic() + timeout
    last_err = None
    while time.monotonic() < deadline:
        try:
            with open(path, 'r+b', buffering=0) as pipe:
                data = (json.dumps(payload, ensure_ascii=False) + '\n').encode('utf-8')
                pipe.write(data)
                buf = bytearray()
                while True:
                    ch = pipe.read(1)
                    if not ch or ch == b'\n':
                        break
                    buf.extend(ch)
                return json.loads(buf.decode('utf-8'))
        except OSError as exc:
            last_err = exc
            time.sleep(0.05)
    raise RuntimeError(f'control pipe request failed: {last_err}')


def write_private_config(root: Path, cfg: dict):
    cfg_dir = root / 'VoiceType'
    cfg_dir.mkdir(parents=True, exist_ok=True)
    dst = cfg_dir / 'config.json'
    dst.write_text(json.dumps(cfg, ensure_ascii=False, indent=2), encoding='utf-8')
    subprocess.run(
        ['icacls', str(cfg_dir), '/inheritance:r', '/grant:r', f'{os.getlogin()}:F'],
        check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
    )
    subprocess.run(
        ['icacls', str(dst), '/inheritance:r', '/grant:r', f'{os.getlogin()}:F'],
        check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
    )


def check_session_1():
    kernel32 = ctypes.windll.kernel32
    sid = wintypes.DWORD(0)
    ok = kernel32.ProcessIdToSessionId(kernel32.GetCurrentProcessId(), ctypes.byref(sid))
    require(ok and sid.value == 1, f'Must run in interactive Session 1, got session={sid.value}')
    out = subprocess.check_output(
        ['pwsh', '-NoProfile', '-Command', '(Get-Process LogonUI -ErrorAction SilentlyContinue).Count'],
        text=True,
    ).strip()
    require(out in ('', '0'), 'Desktop is locked (LogonUI active)')
    return sid.value


class Win32TestApp:
    """Native Win32 window with normal EDITs and ES_PASSWORD EDIT for deterministic readback."""

    def __init__(self):
        self.ready = threading.Event()
        self.stop_evt = threading.Event()
        self.win_a = 0
        self.win_b = 0
        self.win_fs = 0
        self.edit_1 = 0
        self.edit_pwd = 0
        self.edit_2 = 0
        self.edit_b = 0
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()
        require(self.ready.wait(5.0), 'Win32 test window failed to initialize')

    def _run(self):
        user32 = ctypes.windll.user32
        kernel32 = ctypes.windll.kernel32
        WNDPROC = ctypes.WINFUNCTYPE(ctypes.c_longlong, wintypes.HWND, wintypes.UINT,
                                     wintypes.WPARAM, wintypes.LPARAM)

        class WNDCLASSEXW(ctypes.Structure):
            _fields_ = [
                ('cbSize', wintypes.UINT),
                ('style', wintypes.UINT),
                ('lpfnWndProc', WNDPROC),
                ('cbClsExtra', ctypes.c_int),
                ('cbWndExtra', ctypes.c_int),
                ('hInstance', wintypes.HINSTANCE),
                ('hIcon', wintypes.HICON),
                ('hCursor', wintypes.HANDLE),
                ('hbrBackground', wintypes.HBRUSH),
                ('lpszMenuName', wintypes.LPCWSTR),
                ('lpszClassName', wintypes.LPCWSTR),
                ('hIconSm', wintypes.HICON),
            ]

        user32.DefWindowProcW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
        user32.DefWindowProcW.restype = ctypes.c_longlong

        @WNDPROC
        def wndproc(hwnd, msg, wp, lp):
            if msg == 0x0010:  # WM_CLOSE
                user32.PostQuitMessage(0)
                return 0
            return user32.DefWindowProcW(hwnd, msg, wp, lp)

        self._wndproc = wndproc
        hinst = kernel32.GetModuleHandleW(None)
        cls_name = f'VTDesktopTestWnd_{os.getpid()}'
        wc = WNDCLASSEXW()
        wc.cbSize = ctypes.sizeof(WNDCLASSEXW)
        wc.lpfnWndProc = wndproc
        wc.hInstance = hinst
        wc.lpszClassName = cls_name
        user32.RegisterClassExW(ctypes.byref(wc))

        WS_OVERLAPPEDWINDOW = 0x00CF0000
        WS_VISIBLE = 0x10000000
        WS_CHILD = 0x40000000
        WS_BORDER = 0x00800000
        ES_AUTOHSCROLL = 0x0080
        ES_PASSWORD = 0x0020

        self.win_a = user32.CreateWindowExW(
            0, cls_name, 'VT Test Window A', WS_OVERLAPPEDWINDOW | WS_VISIBLE,
            120, 120, 520, 260, 0, 0, hinst, 0)
        self.edit_1 = user32.CreateWindowExW(
            0, 'EDIT', '', WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            20, 20, 460, 32, self.win_a, 101, hinst, 0)
        self.edit_pwd = user32.CreateWindowExW(
            0, 'EDIT', '', WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | ES_PASSWORD,
            20, 70, 460, 32, self.win_a, 102, hinst, 0)
        self.edit_2 = user32.CreateWindowExW(
            0, 'EDIT', '', WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            20, 120, 460, 32, self.win_a, 103, hinst, 0)

        self.win_b = user32.CreateWindowExW(
            0, cls_name, 'VT Test Window B', WS_OVERLAPPEDWINDOW | WS_VISIBLE,
            680, 120, 420, 180, 0, 0, hinst, 0)
        self.edit_b = user32.CreateWindowExW(
            0, 'EDIT', '', WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            20, 20, 360, 32, self.win_b, 201, hinst, 0)
        WS_POPUP = 0x80000000
        self.win_fs = user32.CreateWindowExW(
            0, cls_name, 'VT Test Fullscreen', WS_POPUP,
            0, 0, 640, 480, 0, 0, hinst, 0)

        self.ready.set()
        msg = wintypes.MSG()
        while not self.stop_evt.is_set():
            if user32.PeekMessageW(ctypes.byref(msg), 0, 0, 0, 1):
                if msg.message == 0x0012:  # WM_QUIT
                    break
                user32.TranslateMessage(ctypes.byref(msg))
                user32.DispatchMessageW(ctypes.byref(msg))
            else:
                time.sleep(0.005)
        user32.DestroyWindow(self.win_fs)
        user32.DestroyWindow(self.win_b)
        user32.DestroyWindow(self.win_a)

    def focus_control(self, parent_hwnd, ctrl_hwnd):
        user32 = ctypes.windll.user32
        kernel32 = ctypes.windll.kernel32
        cur_tid = kernel32.GetCurrentThreadId()
        tgt_tid = user32.GetWindowThreadProcessId(parent_hwnd, None)
        fg = user32.GetForegroundWindow()
        fg_tid = user32.GetWindowThreadProcessId(fg, None) if fg else 0
        attached_fg = False
        attached_tgt = False
        if fg_tid and fg_tid != cur_tid:
            attached_fg = bool(user32.AttachThreadInput(cur_tid, fg_tid, True))
        if tgt_tid and tgt_tid != cur_tid and tgt_tid != fg_tid:
            attached_tgt = bool(user32.AttachThreadInput(cur_tid, tgt_tid, True))
        try:
            user32.ShowWindow(parent_hwnd, 5)
            user32.BringWindowToTop(parent_hwnd)
            user32.SetForegroundWindow(parent_hwnd)
            user32.SetFocus(ctrl_hwnd)
        finally:
            if attached_tgt:
                user32.AttachThreadInput(cur_tid, tgt_tid, False)
            if attached_fg:
                user32.AttachThreadInput(cur_tid, fg_tid, False)
        time.sleep(0.2)

    def get_text(self, ctrl_hwnd):
        user32 = ctypes.windll.user32
        WM_GETTEXTLENGTH = 0x000E
        WM_GETTEXT = 0x000D
        length = user32.SendMessageW(ctrl_hwnd, WM_GETTEXTLENGTH, 0, 0)
        buf = ctypes.create_unicode_buffer(length + 2)
        user32.SendMessageW(ctrl_hwnd, WM_GETTEXT, length + 1, buf)
        return buf.value

    def set_text(self, ctrl_hwnd, text):
        ctypes.windll.user32.SendMessageW(ctrl_hwnd, 0x000C, 0, text)

    def show_fullscreen_on(self, target_hwnd):
        user32 = ctypes.windll.user32

        class MONITORINFO(ctypes.Structure):
            _fields_ = [
                ('cbSize', wintypes.DWORD),
                ('rcMonitor', wintypes.RECT),
                ('rcWork', wintypes.RECT),
                ('dwFlags', wintypes.DWORD),
            ]

        user32.MonitorFromWindow.argtypes = [wintypes.HWND, wintypes.DWORD]
        user32.MonitorFromWindow.restype = wintypes.HANDLE
        user32.GetMonitorInfoW.argtypes = [wintypes.HANDLE, ctypes.POINTER(MONITORINFO)]
        user32.GetMonitorInfoW.restype = wintypes.BOOL
        monitor = user32.MonitorFromWindow(target_hwnd, 2)  # MONITOR_DEFAULTTONEAREST
        mi = MONITORINFO()
        mi.cbSize = ctypes.sizeof(mi)
        require(bool(user32.GetMonitorInfoW(monitor, ctypes.byref(mi))), 'GetMonitorInfoW failed')
        r = mi.rcMonitor
        SWP_SHOWWINDOW = 0x0040
        user32.SetWindowPos(
            self.win_fs, 0, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_SHOWWINDOW
        )
        self.focus_control(self.win_fs, self.win_fs)

    def hide_fullscreen(self):
        ctypes.windll.user32.ShowWindow(self.win_fs, 0)  # SW_HIDE
        self.focus_control(self.win_a, self.edit_1)

    def close(self):
        self.stop_evt.set()
        self.thread.join(timeout=3.0)


def get_clipboard_text():
    user32 = ctypes.windll.user32
    kernel32 = ctypes.windll.kernel32
    CF_UNICODETEXT = 13
    user32.GetClipboardData.restype = ctypes.c_void_p
    kernel32.GlobalLock.argtypes = [ctypes.c_void_p]
    kernel32.GlobalLock.restype = ctypes.c_void_p
    kernel32.GlobalUnlock.argtypes = [ctypes.c_void_p]
    for _ in range(20):
        if user32.OpenClipboard(0):
            try:
                h = user32.GetClipboardData(CF_UNICODETEXT)
                if not h:
                    return ''
                ptr = kernel32.GlobalLock(h)
                try:
                    return ctypes.wstring_at(ptr)
                finally:
                    kernel32.GlobalUnlock(h)
            finally:
                user32.CloseClipboard()
        time.sleep(0.05)
    raise RuntimeError('OpenClipboard failed')


def snapshot_plain_clipboard():
    """Return (is_plain_only, text) without clobbering images/rich formats."""
    user32 = ctypes.windll.user32
    PLAIN_FORMATS = {1, 7, 13, 16}  # CF_TEXT, CF_OEMTEXT, CF_UNICODETEXT, CF_LOCALE
    for _ in range(20):
        if user32.OpenClipboard(0):
            try:
                fid = 0
                while True:
                    fid = user32.EnumClipboardFormats(fid)
                    if not fid:
                        break
                    if fid not in PLAIN_FORMATS:
                        return False, ''
            finally:
                user32.CloseClipboard()
            return True, get_clipboard_text()
        time.sleep(0.05)
    raise RuntimeError('snapshot_plain_clipboard failed')


def set_clipboard_text(text, owner_hwnd):
    user32 = ctypes.windll.user32
    kernel32 = ctypes.windll.kernel32
    CF_UNICODETEXT = 13
    GMEM_MOVEABLE = 0x0002
    kernel32.GlobalAlloc.argtypes = [wintypes.UINT, ctypes.c_size_t]
    kernel32.GlobalAlloc.restype = ctypes.c_void_p
    kernel32.GlobalLock.argtypes = [ctypes.c_void_p]
    kernel32.GlobalLock.restype = ctypes.c_void_p
    kernel32.GlobalUnlock.argtypes = [ctypes.c_void_p]
    user32.SetClipboardData.argtypes = [wintypes.UINT, ctypes.c_void_p]
    user32.SetClipboardData.restype = ctypes.c_void_p
    raw = (text + '\0').encode('utf-16-le')
    for _ in range(20):
        if user32.OpenClipboard(owner_hwnd):
            try:
                require(bool(user32.EmptyClipboard()), 'EmptyClipboard failed')
                h = kernel32.GlobalAlloc(GMEM_MOVEABLE, len(raw))
                ptr = kernel32.GlobalLock(h)
                ctypes.memmove(ptr, raw, len(raw))
                kernel32.GlobalUnlock(h)
                require(bool(user32.SetClipboardData(CF_UNICODETEXT, h)), 'SetClipboardData failed')
                return
            finally:
                user32.CloseClipboard()
        time.sleep(0.05)
    raise RuntimeError('set_clipboard_text failed')


def wait_for(predicate, timeout=5.0, desc='condition'):
    deadline = time.monotonic() + timeout
    last = None
    while time.monotonic() < deadline:
        last = predicate()
        if last:
            return last
        time.sleep(0.05)
    raise AssertionError(f'Timed out waiting for {desc} (last={last})')


def main():
    require(os.name == 'nt', 'Windows only')
    exe = Path(sys.argv[1]).resolve()
    require(exe.is_file(), f'missing fixture exe: {exe}')
    require(b'VT_OFFLINE_FIXTURE' in exe.read_bytes(), 'exe missing VT_OFFLINE_FIXTURE')
    session_id = check_session_1()
    print(f'SESSION_ID={session_id} DESKTOP=UNLOCKED')

    # PostMessageW must use the same physical client coordinates as the fixture.
    user32 = ctypes.windll.user32
    user32.SetProcessDpiAwarenessContext.argtypes = [ctypes.c_void_p]
    user32.SetProcessDpiAwarenessContext.restype = wintypes.BOOL
    per_monitor_v2 = ctypes.c_void_p(-4)  # DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    if not user32.SetProcessDpiAwarenessContext(per_monitor_v2):
        # A manifest can already have set the process context.
        user32.GetThreadDpiAwarenessContext.restype = ctypes.c_void_p
        user32.AreDpiAwarenessContextsEqual.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
        require(user32.AreDpiAwarenessContextsEqual(user32.GetThreadDpiAwarenessContext(), per_monitor_v2),
                'Desktop test requires PerMonitorV2 DPI awareness')

    root = Path(tempfile.mkdtemp(prefix='vt-offline-desktop-'))
    asr_calls = []
    polish_calls = []
    polish_delay = [0.0]

    def recognize(ws):
        ws.recv(timeout=5)
        ws.send(asr_frame('draft', False))
        ws.recv(timeout=5)
        asr_calls.append(1)
        ws.send(asr_frame(SAMPLE_TEXT, True))

    class Polish(BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            pass

        def do_POST(self):
            req = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
            polish_calls.append(req)
            if polish_delay[0] > 0:
                time.sleep(polish_delay[0])
            data = json.dumps({'choices': [{'finish_reason': 'stop',
                                            'message': {'content': POLISHED_TEXT}}]}).encode('utf-8')
            try:
                self.send_response(200)
                self.send_header('Content-Length', str(len(data)))
                self.end_headers()
                self.wfile.write(data)
            except OSError:
                pass

    win_app = Win32TestApp()
    proc = None
    try:
        with serve(recognize, '127.0.0.1', 0, close_timeout=1) as ws, \
                ThreadingHTTPServer(('127.0.0.1', 0), Polish) as http:
            ws_port = ws.socket.getsockname()[1]
            http_port = http.server_port
            threading.Thread(target=ws.serve_forever, daemon=True).start()
            threading.Thread(target=http.serve_forever, daemon=True).start()

            def base_cfg(injection_mode='unicode', polish_enabled=False,
                         preview_position='caret'):
                return {
                    'schema_version': 1,
                    'general': {
                        'hotkey': 'F8',
                        'audio_device': '',
                        'audio_pre_roll': False,
                        'injection_mode': injection_mode,
                        'hotwords': [],
                        'context': '',
                    },
                    'asr': {
                        'provider': 'volcengine',
                        'volcengine': {'speech_api_key': 'fixture-key'},
                    },
                    'polish': {
                        'enabled': polish_enabled,
                        'active_profile': 'local',
                        'profiles': [{
                            'id': 'local',
                            'name': 'Local',
                            'protocol': 'openai_chat',
                            'base_url': f'http://127.0.0.1:{http_port}/v1/chat/completions',
                            'api_key': 'fixture-polish',
                            'model': 'fixture-model',
                            'timeout_base_sec': 5,
                            'timeout_max_sec': 30,
                        }],
                    },
                    'corrections': {'enabled': False, 'words': {}},
                    'ui': {
                        'skin': 'classic',
                        'settings_theme': 'auto',
                        'preview_position': preview_position,
                    },
                }

            write_private_config(root, base_cfg('unicode', False))
            env = dict(os.environ, NO_PROXY='*', no_proxy='*', VT_POLISH_PORT=str(http_port))
            if 'QT_PLUGIN_PATH' not in env and Path(r'D:\Qt\6.12.0\msvc2022_64\plugins').is_dir():
                env['QT_PLUGIN_PATH'] = r'D:\Qt\6.12.0\msvc2022_64\plugins'
            for k in list(env):
                if k.lower() in ('all_proxy', 'http_proxy', 'https_proxy'):
                    del env[k]
            proc = subprocess.Popen(
                [str(exe), '--config-dir', str(root), '--ws-url', f'ws://127.0.0.1:{ws_port}'],
                env=env,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
            )

            def try_status():
                if proc.poll() is not None:
                    out, err = proc.communicate(timeout=2)
                    raise RuntimeError(f'fixture exited early rc={proc.returncode} out={out!r} err={err!r}')
                try:
                    return pipe_request({'cmd': 'status'}, timeout=0.3)
                except RuntimeError:
                    return None

            try:
                st = wait_for(try_status, timeout=10.0, desc='fixture ready')
                require(st['ready'] is True, f'bar not ready: {st}')

                # T1: Verify Win32 WS_EX_NOACTIVATE style + no focus-steal during show, menu, drag
                GWL_EXSTYLE = -20
                WS_EX_NOACTIVATE = 0x08000000
                WS_EX_TOPMOST = 0x00000008
                WS_EX_TRANSPARENT = 0x00000020
                ex_style = user32.GetWindowLongW(st['hwnd'], GWL_EXSTYLE)
                require((ex_style & WS_EX_NOACTIVATE) != 0 and (ex_style & WS_EX_TOPMOST) != 0,
                        f'bar missing WS_EX_NOACTIVATE|WS_EX_TOPMOST: ex_style=0x{ex_style:x}')
                prev_ex = user32.GetWindowLongW(st['previewHwnd'], GWL_EXSTYLE)
                require((prev_ex & WS_EX_NOACTIVATE) != 0 and
                        (prev_ex & WS_EX_TOPMOST) != 0 and
                        (prev_ex & WS_EX_TRANSPARENT) != 0,
                        f'preview missing WS_EX_NOACTIVATE|TOPMOST|TRANSPARENT: 0x{prev_ex:x}')
                require(st['previewVisible'] is False and st['previewPosition'] == 'caret',
                        f'unexpected initial preview state: {st}')
                win_app.focus_control(win_app.win_a, win_app.edit_1)
                require(user32.GetForegroundWindow() == win_app.win_a, 'failed to focus Win A')
                r_show = pipe_request({'cmd': 'show'})
                require(user32.GetForegroundWindow() == win_app.win_a, f'show stole focus: {r_show}')
                r_menu = pipe_request({'cmd': 'menu'})
                require(r_menu['menu'] is True, f'menu did not open: {r_menu}')
                menu_ex = user32.GetWindowLongW(r_menu['menuHwnd'], GWL_EXSTYLE)
                require((menu_ex & WS_EX_NOACTIVATE) != 0, f'menu missing WS_EX_NOACTIVATE: 0x{menu_ex:x}')
                require(user32.GetForegroundWindow() == win_app.win_a, f'menu stole focus: {r_menu}')
                # Address only the fixture HWND. Qt routes client coordinates to the child button.
                hwnd = r_menu['menuHwnd']
                activate = user32.SendMessageW(hwnd, 0x0021, hwnd, (0x0201 << 16) | 1)
                require(activate == 3, f'WM_MOUSEACTIVATE did not return MA_NOACTIVATE: {activate}')
                target = pipe_request({'cmd': 'status'})
                point = target['toggleX'] | (target['toggleY'] << 16)
                for msg, buttons in ((0x0200, 0), (0x0201, 1), (0x0202, 0)):
                    require(user32.PostMessageW(hwnd, msg, buttons, point), 'menu mouse event failed')
                wait_for(lambda: not pipe_request({'cmd': 'status'})['menu'], desc='menu action')
                clicked = pipe_request({'cmd': 'status'})
                require(clicked['menuActions'] == target['menuActions'] + 1,
                        f'expected exactly one wordbook action: {clicked}')
                cfg = json.loads((root / 'VoiceType/config.json').read_text(encoding='utf-8'))
                require(cfg['corrections']['enabled'] is True, 'wordbook action not applied')
                require(user32.GetForegroundWindow() == win_app.win_a, 'menu click stole focus')
                r_move = pipe_request({'cmd': 'move', 'x': 240, 'y': 200})
                require(user32.GetForegroundWindow() == win_app.win_a, f'drag stole focus: {r_move}')
                print('PASS T1: WS_EX_NOACTIVATE|WS_EX_TOPMOST verified + MA_NOACTIVATE + one child click without focus steal on show/menu/drag')

                # T2: Password field refusal + same-window positive Unicode injection
                win_app.focus_control(win_app.win_a, win_app.edit_pwd)
                f_pwd = pipe_request({'cmd': 'focus'})
                require(f_pwd['password'] is True, f'password edit not detected: {f_pwd}')
                r_pwd = pipe_request({'cmd': 'press'})
                time.sleep(0.2)
                r_pwd2 = pipe_request({'cmd': 'status'})
                require(r_pwd2['mode'] == 'idle' and r_pwd2['deliveries'] == 0,
                        f'password field was not rejected: {r_pwd} / {r_pwd2}')
                require(win_app.get_text(win_app.edit_pwd) == '', 'password field got text')

                win_app.focus_control(win_app.win_a, win_app.edit_1)
                win_app.set_text(win_app.edit_1, '')
                f_ok = pipe_request({'cmd': 'focus'})
                require(f_ok['password'] is False and f_ok['elevated'] is False,
                        f'positive control focus failed: {f_ok}')
                pipe_request({'cmd': 'press'})
                wait_for(lambda: pipe_request({'cmd': 'status'})['mode'] == 'recording', desc='recording mode')
                busy = pipe_request({'cmd': 'reload'})
                require(busy['mode'] == 'recording' and busy['reloadPending'], 'reload interrupted dictation')

                def wait_preview_draft():
                    st_now = pipe_request({'cmd': 'status'})
                    if st_now['previewVisible'] and st_now['previewText'] == 'draft':
                        return st_now
                    return None
                st_live = wait_for(wait_preview_draft, desc='live preview draft visible')
                require(user32.GetForegroundWindow() == win_app.win_a,
                        f'live preview stole focus: {st_live}')
                prev_rect = wintypes.RECT()
                edit_rect = wintypes.RECT()
                require(bool(user32.GetWindowRect(st_live['previewHwnd'], ctypes.byref(prev_rect))) and
                        bool(user32.GetWindowRect(win_app.edit_1, ctypes.byref(edit_rect))),
                        'failed to inspect preview/edit geometry')
                require(abs(prev_rect.left - edit_rect.left) <= 120 and
                        abs(prev_rect.bottom - edit_rect.top) <= 80,
                        f'caret preview did not anchor near edit_1: prev={prev_rect.left, prev_rect.top, prev_rect.right, prev_rect.bottom} edit={edit_rect.left, edit_rect.top, edit_rect.right, edit_rect.bottom}')
                pipe_request({'cmd': 'finish'})
                wait_for(lambda: pipe_request({'cmd': 'status'})['deliveries'] == 1, desc='unicode delivery 1')
                wait_for(lambda: not pipe_request({'cmd': 'status'})['reloadPending'], desc='idle reload')
                st_after = pipe_request({'cmd': 'status'})
                require(st_after['previewVisible'] is False and st_after['previewText'] == '',
                        f'preview did not clear after delivery: {st_after}')

                # T2b: Cancel hides preview immediately without injecting text.
                pipe_request({'cmd': 'press'})
                wait_for(wait_preview_draft, desc='T2b live preview draft visible')
                pipe_request({'cmd': 'cancel'})
                wait_for(lambda: pipe_request({'cmd': 'status'})['mode'] == 'idle', desc='T2b cancel idle')
                st_cancel = pipe_request({'cmd': 'status'})
                require(st_cancel['previewVisible'] is False and st_cancel['previewText'] == '',
                        f'preview stuck after cancel: {st_cancel}')
                wait_for(lambda: win_app.get_text(win_app.edit_1) == SAMPLE_TEXT, timeout=2.0,
                         desc='unicode message queue drain')
                got = win_app.get_text(win_app.edit_1)
                require(got == SAMPLE_TEXT,
                        f'Unicode readback mismatch: got={ascii(got)} want={ascii(SAMPLE_TEXT)}')
                print(f'PASS T2: ES_PASSWORD refused + same-window positive Unicode exact match ({ascii(got)})')

                # T3: Focus change inside same window & cross-window focus loss during polish delay
                polish_delay[0] = 0.8
                write_private_config(root, base_cfg('unicode', True))
                pipe_request({'cmd': 'reload'})

                # T3a: Same-HWND control switch (edit_1 -> edit_2)
                win_app.set_text(win_app.edit_1, '')
                win_app.set_text(win_app.edit_2, '')
                win_app.focus_control(win_app.win_a, win_app.edit_1)
                pipe_request({'cmd': 'press'})
                wait_for(lambda: pipe_request({'cmd': 'status'})['mode'] == 'recording', desc='T3a recording')
                pipe_request({'cmd': 'finish'})

                def wait_polishing():
                    st_now = pipe_request({'cmd': 'status'})
                    return st_now if st_now['mode'] == 'polishing' else None

                st_pol = wait_for(wait_polishing, desc='T3a polishing')
                require(st_pol['previewVisible'] is True and st_pol['previewText'] == SAMPLE_TEXT,
                        f'preview should stay visible during polishing: {st_pol}')
                win_app.focus_control(win_app.win_a, win_app.edit_2)
                time.sleep(1.1)
                st3a = pipe_request({'cmd': 'status'})
                require(st3a['deliveries'] == 1 and st3a['previewVisible'] is False,
                        f'T3a late result delivered or preview stuck after focus switch: {st3a}')
                require(win_app.get_text(win_app.edit_1) == '' and win_app.get_text(win_app.edit_2) == '',
                        'T3a text leaked into edit_1/edit_2')

                # T3b: Cross-window focus loss (win_a -> win_b)
                win_app.set_text(win_app.edit_b, '')
                win_app.focus_control(win_app.win_a, win_app.edit_1)
                pipe_request({'cmd': 'press'})
                wait_for(lambda: pipe_request({'cmd': 'status'})['mode'] == 'recording', desc='T3b recording')
                pipe_request({'cmd': 'finish'})
                wait_for(lambda: pipe_request({'cmd': 'status'})['mode'] == 'polishing', desc='T3b polishing')
                win_app.focus_control(win_app.win_b, win_app.edit_b)
                time.sleep(1.1)
                st3b = pipe_request({'cmd': 'status'})
                require(st3b['deliveries'] == 1, f'T3b late result delivered after window switch: {st3b}')
                require(win_app.get_text(win_app.edit_1) == '' and win_app.get_text(win_app.edit_b) == '',
                        'T3b text leaked into win_a/win_b')
                print('PASS T3: same-window control switch and cross-window focus loss discard delayed polish')

                # T5: Fullscreen auto-hide and auto-restore on the bar's monitor
                st_pre_fs = pipe_request({'cmd': 'status'})
                require(st_pre_fs['barVisible'] is True and st_pre_fs['fullscreenHidden'] is False,
                        f'bar should be visible before fullscreen: {st_pre_fs}')
                win_app.show_fullscreen_on(st['hwnd'])
                try:
                    wait_for(
                        lambda: (
                            (s := pipe_request({'cmd': 'status'}))['barVisible'] is False
                            and s['fullscreenHidden'] is True
                        ),
                        timeout=3.0,
                        desc='T5 bar auto-hide on fullscreen',
                    )
                    require(user32.IsWindowVisible(st['hwnd']) == 0,
                            'bar HWND still visible during fullscreen')
                finally:
                    win_app.hide_fullscreen()
                wait_for(
                    lambda: (
                        (s := pipe_request({'cmd': 'status'}))['barVisible'] is True
                        and s['fullscreenHidden'] is False
                    ),
                    timeout=3.0,
                    desc='T5 bar auto-restore after fullscreen',
                )
                require(user32.IsWindowVisible(st['hwnd']) != 0,
                        'bar HWND did not restore after fullscreen')
                require(user32.GetForegroundWindow() == win_app.win_a,
                        'restoring bar after fullscreen stole foreground focus')
                ex_after_fs = user32.GetWindowLongW(st['hwnd'], GWL_EXSTYLE)
                require((ex_after_fs & WS_EX_TOPMOST) != 0,
                        f'bar lost WS_EX_TOPMOST after fullscreen restore: 0x{ex_after_fs:x}')
                print('PASS T5: bar auto-hides for same-monitor fullscreen and restores topmost without focus steal')

                # T4: Clipboard Safe-Paste mode (delivery + clipboard restoration)
                # Refuse to overwrite non-plain-text user clipboard; restore only if still owned by us.
                plain_ok, saved_user_clip = snapshot_plain_clipboard()
                require(plain_ok, 'refusing T4: user clipboard currently holds non-text formats')
                polish_delay[0] = 0.0
                write_private_config(root, base_cfg('clipboard', False))
                pipe_request({'cmd': 'reload'})
                t4_seq = 0
                try:
                    set_clipboard_text('ORIGINAL_USER_CLIP_2026', win_app.win_a)
                    win_app.set_text(win_app.edit_1, '')
                    win_app.focus_control(win_app.win_a, win_app.edit_1)
                    pipe_request({'cmd': 'press'})
                    wait_for(lambda: pipe_request({'cmd': 'status'})['mode'] == 'recording', desc='T4 recording')
                    pipe_request({'cmd': 'finish'})
                    deadline = time.monotonic() + 5.0
                    st4 = {}
                    while time.monotonic() < deadline:
                        st4 = pipe_request({'cmd': 'status'})
                        if st4['deliveries'] == 2 or (st4['mode'] == 'idle' and st4.get('error')):
                            break
                        time.sleep(0.05)
                    require(st4.get('deliveries') == 2, f'clipboard delivery 2 failed: status={ascii(st4)}')
                    wait_for(lambda: win_app.get_text(win_app.edit_1) == SAMPLE_TEXT, timeout=2.0,
                             desc='clipboard message queue drain')
                    got_clip = win_app.get_text(win_app.edit_1)
                    require(got_clip == SAMPLE_TEXT,
                            f'Clipboard mode readback mismatch: got={ascii(got_clip)}')
                    wait_for(lambda: get_clipboard_text() == 'ORIGINAL_USER_CLIP_2026', timeout=3.0,
                             desc='clipboard restore')
                    t4_seq = user32.GetClipboardSequenceNumber()
                    print('PASS T4: clipboard safe-paste delivered exact text and restored original clipboard')
                finally:
                    if t4_seq and user32.GetClipboardSequenceNumber() == t4_seq:
                        set_clipboard_text(saved_user_clip, win_app.win_a)

                pipe_request({'cmd': 'quit'})
                proc.wait(timeout=5)
                proc = None
                require(len(asr_calls) == 4, f'unexpected loopback ASR call count: {len(asr_calls)}')
                require(len(polish_calls) == 2, f'unexpected loopback polish call count: {len(polish_calls)}')
            finally:
                ws.shutdown()
                http.shutdown()
    finally:
        if proc and proc.poll() is None:
            proc.terminate()
        win_app.close()
        subprocess.run(['cmd', '/d', '/c', 'rmdir', '/s', '/q', str(root)],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    print('PASS: Windows Session 1 interactive desktop loopback verification (T1-T5)')


if __name__ == '__main__':
    main()
