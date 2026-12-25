"""Synthetic loopback only. Run with Python 3.10+ and websockets >= 12."""
import gzip
import json
import os
import struct
import subprocess
import sys
import tempfile
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Thread

from websockets.sync.server import serve

RAW = '打开蓝图，再打开蓝图'
CASES = ['raw', 'edited', 'skip', 'cancel', 'timeout', 'lost', 'password', 'uipi', 'changed', 'commit_arm']
POLISH_CASES = [c for c in CASES if c not in ('raw', 'commit_arm')]


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def frame(last):
    body = json.dumps({'result': {'text': RAW if last else 'draft'}}).encode()
    return struct.pack('>BBBBI', 0x11, 0x92 if last else 0x90, 0x10, 0, len(body)) + body


def run(exe, root):
    env = dict(os.environ, LOCALAPPDATA=str(root), XDG_CONFIG_HOME=str(root),
               NO_PROXY='*', no_proxy='*')
    for key in list(env):
        if key.lower() in ('all_proxy', 'http_proxy', 'https_proxy'):
            del env[key]
    calls, posts = [], []

    def recognize(ws):
        request = ws.recv(timeout=5)
        ws.send(frame(False))  # Also confirms on-demand capture is ready before Finish.
        last = ws.recv(timeout=5)
        calls.append((dict(ws.request.headers), request, last[1]))
        ws.send(frame(True))

    class Polish(BaseHTTPRequestHandler):
        def log_message(self, format, *args):
            pass

        def do_POST(self):
            request = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
            posts.append(({k.lower(): v for k, v in self.headers.items()}, request))
            case = request['model']
            if case in ('timeout', 'cancel', 'skip'):
                (root / (case + '.received')).touch()
                time.sleep(4)
            data = json.dumps({'choices': [{'finish_reason': 'stop',
                                            'message': {'content': '请打开蓝图。'}}]}).encode()
            try:
                self.send_response(200)
                self.send_header('Content-Length', str(len(data)))
                self.end_headers()
                self.wfile.write(data)
            except (ConnectionResetError, BrokenPipeError, ConnectionAbortedError):
                if case not in ('timeout', 'cancel', 'skip'):
                    raise

    def harness(*args):
        subprocess.run([exe, *args], cwd=root, env=env, check=True, timeout=60)

    if os.name == 'nt':
        (root / 'destination').mkdir()
        subprocess.run(['cmd', '/d', '/c', 'mklink', '/J', 'junction', 'destination'],
                       cwd=root, check=True, stdout=subprocess.DEVNULL)
    with serve(recognize, '127.0.0.1', 0, close_timeout=1) as ws, \
            ThreadingHTTPServer(('127.0.0.1', 0), Polish) as http:
        env['VT_ASR_PORT'] = str(ws.socket.getsockname()[1])
        env['VT_POLISH_PORT'] = str(http.server_port)
        for server in (ws, http):
            Thread(target=server.serve_forever, daemon=True).start()
        try:
            harness('--loopback')
            if os.name == 'nt':
                subprocess.run(['icacls', 'VoiceType/config.json', '/grant', '*S-1-1-0:R'],
                               cwd=root, check=True, stdout=subprocess.DEVNULL)
                harness('--unsafe')
        finally:
            ws.shutdown()
            http.shutdown()

    require(len(calls) == len(CASES), f'unexpected ASR count: {len(calls)}')
    require(len(posts) == len(POLISH_CASES), f'unexpected polish count: {len(posts)}')
    for case, (headers, request, last) in zip(CASES, calls, strict=True):
        payload = json.loads(gzip.decompress(request[12:]))
        context = json.loads(payload['request']['corpus']['context'])
        require(headers['x-api-key'] == 'single-speech-' + case and last == 0x23, 'ASR route')
        require(context == {'hotwords': [{'word': 'Qt'}], 'context_type': 'dialog_ctx',
                            'context_data': [{'text': 'single-context'}]}, 'ASR context')
        for private in ('蓝图', 'Blue', '未命中', 'private-term', 'single-polish'):
            require(private not in str((headers, payload)), 'private data in ASR')
    for case, (headers, request) in zip(POLISH_CASES, posts, strict=True):
        require(headers['authorization'] == 'Bearer single-polish' and request['model'] == case,
                'polish route')
        system, user = request['messages']
        require(user == {'role': 'user', 'content': RAW}, 'polish must receive only raw final')
        for hint in ('术语参考：Qt', '蓝图 → Blue', '未命中 → private-term'):
            require(hint in system['content'], 'missing hotword or full corrections book')
        for private in ('single-speech', 'single-context', 'draft'):
            require(private not in str((headers, request)), 'private data in polish')
    print(f'PASS: {len(calls)} ASR sessions, {len(posts)} polish requests, privacy and cancellation')


if __name__ == '__main__':
    executable = Path(sys.argv[1]).resolve(strict=True)
    if os.name == 'nt':
        require(executable.name.lower() == 'check-win-session.exe' and
                'build-win-fixture' in executable.parts, 'refusing non-fixture binary')
    with tempfile.TemporaryDirectory(prefix='vt-offline-') as directory:
        run(executable, Path(directory).resolve())
