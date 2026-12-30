"""Local ASR and polish peers for scripts/check-input --core. Synthetic data only."""
import gzip
import json
import os
import struct
import time
from contextlib import contextmanager
from http.server import BaseHTTPRequestHandler, HTTPServer
from importlib import import_module
from pathlib import Path
from threading import Thread

GLib = import_module('gi.repository.GLib')
serve = import_module('websockets.sync.server').serve


@contextmanager
def services():
    config = Path(os.environ['XDG_CONFIG_HOME']) / 'VoiceType'
    config.mkdir()
    key = config / 'ark.json'
    key.write_text(json.dumps({'model': 'fixture', 'api_key': 'local-polish'}))
    key.chmod(0o600)
    book = config / 'corrections.json'
    words = {'蓝图': 'Blue', '未命中': 'private-term'}
    raw = '打开蓝图，再打开蓝图'
    fallback = '打开Blue，再打开Blue'
    asr_calls = []
    posts = []

    def recognize(ws):
        request = ws.recv(timeout=3)
        last = ws.recv(timeout=3)
        asr_calls.append((ws.request.headers.get('X-Api-Key'), last[1], request))
        body = json.dumps({'result': {'text': raw}}).encode()
        ws.send(struct.pack('>BBBBI', 0x11, 0x92, 0x10, 0, len(body)) + body)

    class Polish(BaseHTTPRequestHandler):
        def do_POST(self):
            data = self.rfile.read(int(self.headers['Content-Length']))
            posts.append((self.headers.get('Authorization'), data))
            if len(posts) == 1:
                choice = {'finish_reason': 'stop', 'message': {'content': '请打开蓝图。\n128 没问题。'}}
            else:
                choice = {'finish_reason': 'length', 'message': {'content': '被截断的内容'}}
            body = json.dumps({'choices': [choice]}).encode()
            self.send_response(200)
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)

    def exercise(tap, f8, enter, control, commits, reports):
        unmatched = {'未命中': 'private-term'}
        cases = [
            (words, {}, fallback, 'corrected:raw'),
            (words, words, '请打开蓝图。128 没问题。', 'edited'),
            (words, words, fallback, 'corrected:rejected:truncated'),
            (unmatched, unmatched, raw, 'rejected:truncated'),
            (None, {}, raw, 'rejected:truncated'),
            (words | {'Ⅳ': 'private-term'}, {}, raw, 'rejected:truncated'),
            (words | {'Tag': 'Tag'}, {}, raw, 'rejected:truncated'),
            (words | {'Tag': 'one', 'tag': 'two'}, {}, raw, 'rejected:truncated'),
        ]
        single = config / 'config.json'
        doc = {
            'schema_version': 1,
            'general': {'hotwords': ['Qt'], 'context': 'single-context'},
            'asr': {'volcengine': {'speech_api_key': 'single-speech'}},
            'polish': {'enabled': True, 'active_profile': 'test', 'profiles': [
                {'id': 'test', 'api_key': 'single-polish', 'model': 'single-model'}]},
            'corrections': {'enabled': True, 'words': unmatched},
        }
        legacy_count = len(cases)
        cases.extend([(words, unmatched, raw, 'rejected:truncated'),
                      (words, unmatched, raw, 'rejected:truncated')])
        for n, (entries, expected, text, reason) in enumerate(cases):
            unified = n >= legacy_count
            if n == legacy_count:
                single.write_text(json.dumps(doc))
                single.chmod(0o600)
            if n == legacy_count + 1:
                # Remove both keys and force a microphone teardown/recreation via addon reload.
                gio = import_module('gi.repository.Gio')
                bus = gio.bus_get_sync(gio.BusType.SESSION)
                ini = config.parent / 'fcitx5/conf/voicetype.conf'
                ini.write_text('SpeechApiKey=\nArkApiKey=\n[Hotkey]\n0=F8\n')
                for key_value in ('', 'single-speech'):
                    doc['asr']['volcengine']['speech_api_key'] = key_value
                    single.write_text(json.dumps(doc))
                    bus.call_sync('org.fcitx.Fcitx5', '/controller', 'org.fcitx.Fcitx.Controller1',
                                  'ReloadAddonConfig', GLib.Variant('(s)', ['voicetype']), None,
                                  gio.DBusCallFlags.NONE, 3000, None)
                    if not key_value and control('Toggle') != (False,):
                        raise AssertionError('Empty single-file keys must disable the microphone')
            book.write_text(json.dumps({'enabled': entries is not None, 'words': entries or words}))
            if n == 1:
                (config / 'polish.enabled').touch()
            tap(f8)
            tap(enter)
            deadline = time.monotonic() + 5
            while control() != ('idle',) and time.monotonic() < deadline:
                time.sleep(0.01)
            assert control() == ('idle',)
            while GLib.MainContext.default().iteration(False):
                pass
            assert commits[n:] == [text], commits
            assert len(reports) == n + 1 and reports[n][:3] == (raw, text, reason), reports
            assert len(asr_calls) == n + 1 and len(posts) == n
            speech_key, last, frame = asr_calls[n]
            assert speech_key == ('single-speech' if unified else 'offline-fixture') and last == 0x23
            try:
                payload = json.loads(gzip.decompress(frame[12:]))
                context = json.loads(payload['request']['corpus']['context'])
            except (OSError, ValueError, KeyError) as error:
                raise AssertionError('Invalid ASR request or corpus') from error
            for private in ('蓝图', 'Blue', '未命中', 'private-term', 'local-polish', 'single-polish'):
                assert private not in str(payload), private
            word = 'Qt' if unified else 'Rust'
            assert context == {
                'hotwords': [{'word': word}], 'context_type': 'dialog_ctx',
                'context_data': [{'text': 'single-context' if unified else 'fixture-context'}],
            }
            if not n:
                continue
            auth, data = posts[-1]
            try:
                request = json.loads(data)
            except ValueError as error:
                raise AssertionError('Invalid polish request') from error
            assert auth == ('Bearer single-polish' if unified else 'Bearer local-polish')
            assert request['model'] == ('single-model' if unified else 'fixture')
            system, user = request['messages']
            assert user == {'role': 'user', 'content': raw}
            assert system['role'] == 'system' and f'术语参考：{word}' in system['content']
            pairs = [line for line in system['content'].splitlines()
                     if ' → ' in line and not line.startswith('个人纠错参考')]
            assert sorted(pairs) == sorted(f'{k} → {v}' for k, v in expected.items()), pairs
            if not expected:
                assert 'private-term' not in str(request) and 'Blue' not in str(request)
            for private in ('offline-fixture', 'fixture-context', 'single-speech', 'single-context'):
                assert private not in str(request), private
        print(f'PASS: Fcitx → Rust ABI → loopback ASR/polish, {len(commits)} commits, '
              f'{len(posts)} POSTs, full book, privacy and fallback')

    with serve(recognize, '127.0.0.1', 0) as ws, HTTPServer(('127.0.0.1', 0), Polish) as http:
        os.environ['VT_ASR_PORT'] = str(ws.socket.getsockname()[1])
        os.environ['VT_POLISH_PORT'] = str(http.server_port)
        for server in (ws, http):
            Thread(target=server.serve_forever, daemon=True).start()
        try:
            yield exercise
        finally:
            ws.shutdown()
            http.shutdown()
