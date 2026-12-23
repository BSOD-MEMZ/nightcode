"""End-to-end editor probe. Run: python tests/lsp_ui_probe.py build/NightCode.exe"""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def serve():
    source = sys.stdin.buffer
    while True:
        length = 0
        while True:
            line = source.readline()
            if not line:
                return
            if not line.strip():
                break
            if line.lower().startswith(b'content-length:'):
                length = int(line.split(b':')[1])
        request = json.loads(source.read(length))
        name = request.get('method', '')
        args = request.get('params', {})
        if 'id' not in request:
            continue
        result = None
        if name == 'initialize':
            result = {'capabilities': {'textDocumentSync': 1, 'foldingRangeProvider': True,
                        'documentOnTypeFormattingProvider': {'firstTriggerCharacter': ';'},
                        'codeActionProvider': {'resolveProvider': True}}}
        elif name == 'textDocument/foldingRange':
            result = [{'startLine': 0, 'endLine': 2}]
        elif name == 'textDocument/onTypeFormatting':
            assert args['ch'] == ';' and args['position'] == {'line': 0, 'character': 2}
            pos = {'line': 0, 'character': 0}
            result = [{'range': {'start': pos, 'end': pos}, 'newText': '  '}]
        elif name == 'textDocument/codeAction':
            assert args['context']['only'] == ['quickfix']
            result = [{'title': 'Probe Fix', 'data': {'uri': args['textDocument']['uri']}}]
        elif name == 'codeAction/resolve':
            edit = {'newText': 'b', 'range': {'start': {'line': 0, 'character': 2},
                                             'end': {'line': 0, 'character': 3}}}
            result = {'title': 'Probe Fix', 'edit': {'changes': {args['data']['uri']: [edit]}},
                      'command': {'title': 'Finish', 'command': 'probe.finish', 'arguments': [42]}}
        elif name == 'workspace/executeCommand':
            assert args == {'command': 'probe.finish', 'arguments': [42]}
            Path(os.environ['NC_PROBE_RECEIPT']).write_text('received')
        reply = json.dumps({'jsonrpc': '2.0', 'id': request['id'], 'result': result}).encode()
        sys.stdout.buffer.write(b'Content-Length: %d\r\n\r\n' % len(reply) + reply)
        sys.stdout.buffer.flush()


def probe(exe):
    with tempfile.TemporaryDirectory(prefix='nc-lsp-') as tmp:
        folder = Path(tmp)
        state = folder / 'NightCode'
        state.mkdir()
        (state / 'settings.json').write_text('{"editor.formatOnType": true}', encoding='utf-8')
        (folder / 'clangd.cmd').write_text(f'@"{sys.executable}" -u "{Path(__file__).resolve()}" --server\n')
        sample = folder / 'probe.cpp'
        initial = b'a\nsecond\nthird\n'
        sample.write_bytes(initial)
        receipt = folder / 'command.txt'
        env = dict(os.environ, APPDATA=tmp, PATH=tmp + os.pathsep + os.environ['PATH'], NC_PROBE_RECEIPT=str(receipt))
        log = exe.parent / 'lsp-model-check.txt'
        before = log.stat().st_mtime_ns if log.exists() else 0
        subprocess.run([exe, '--lsp-model-check', folder, sample], cwd=tmp, env=env, check=True, timeout=20)
        assert log.stat().st_mtime_ns > before
        print(log.read_text().strip())
        assert 'formatted=1 folded=1 resolved=1 undo=1' in log.read_text()
        assert receipt.read_text() == 'received' and sample.read_bytes() == initial


if __name__ == '__main__':
    if sys.argv[1] == '--server':
        serve()
    else:
        probe(Path(sys.argv[1]).resolve())
