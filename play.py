#!/usr/bin/env python3
"""Play the recreated first mission in a browser, using your own copy of the game.

Usage: play.py [--game DIR] [--port N] [--no-browser] [--rebuild]
Game data is decoded into local/ on first run. Only this computer can connect.
"""
import argparse, glob, http.server, json, os, shutil, struct, subprocess, sys, threading, urllib.parse, webbrowser
ROOT = os.path.dirname(os.path.abspath(__file__)); L = os.path.join(ROOT, 'local'); X = os.path.join(L, 'extracted')
GUESS = [os.path.expanduser('~/.wine/drive_c/Program Files (x86)/Hasbro Interactive/Battleship SURFACE THUNDER'), r'C:\Program Files (x86)\Hasbro Interactive\Battleship SURFACE THUNDER', r'C:\Program Files\Hasbro Interactive\Battleship SURFACE THUNDER']

def prepare(game, rebuild):
    def tool(n, *a): subprocess.run([sys.executable, '-I', os.path.join(ROOT, 'tools', n), *a], check=True)
    if not glob.glob(X + '/Objects.mgf/*.npf'): print('Unpacking the game archives'); tool('extract_mgf.py', game, X)
    if rebuild or not glob.glob(L + '/models/*.glb'): print('Converting models'); tool('decode_models.py', X, L + '/models')
    if rebuild or not glob.glob(L + '/images/sprites/*.png'): print('Decoding pictures and fonts'); tool('decode_sprites_fonts.py', X, L + '/images')
    old = os.path.exists(L + '/missions/msn00-00.json') and '"lifeboat"' not in open(L + '/missions/msn00-00.json').read()  # decoded before freed rafts had their script
    if rebuild or old or not os.path.exists(L + '/missions/templates.json'): print('Decoding missions'); tool('decode_missions.py', X, os.path.join(game, 'Battleship2.exe'), L + '/missions')
    if rebuild or not os.path.exists(L + '/missions/text.json'):
        T = {}
        for f in glob.glob(X + '/English.mgf/msn*.mgText'):
            d = open(f, 'rb').read(); n, off = struct.unpack_from('<2I', d, 4)
            T[os.path.basename(f)[:5]] = [d[4+o:d.index(b'\0', 4+o)].decode('cp1252') for _, o in struct.iter_unpack('<2I', d[4+off:4+off+8*n])]
        json.dump(T, open(L + '/missions/text.json', 'w'))
    if rebuild or not glob.glob(L + '/sounds/*.wav'):
        os.makedirs(L + '/sounds', exist_ok=True)
        for f in glob.glob(X + '/Sounds.mgf/*.mgSnd'):
            d = open(f, 'rb').read(); _, _, _, size, rate, ch, bits = struct.unpack_from('<7I', d); bits &= 0xffff; pcm = d[len(d)-size:]
            open(f"{L}/sounds/{os.path.basename(f)[:-6]}.wav", 'wb').write(struct.pack('<4sI4s4sIHHIIHH4sI', b'RIFF', 36+size, b'WAVE', b'fmt ', 16, 1, ch, rate, rate*ch*bits//8, ch*bits//8, bits, b'data', size) + pcm)

class Handler(http.server.BaseHTTPRequestHandler):
    DIRS = {'models': (L + '/models', '.glb'), 'missions': (L + '/missions', '.json'), 'sounds': (L + '/sounds', '.wav'), 'sprites': (L + '/images/sprites', '.png'), 'fonts': (L + '/images/fonts', ('.png', '.json'))}
    TYPES = {'.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.json': 'application/json', '.glb': 'model/gltf-binary', '.wav': 'audio/wav', '.png': 'image/png', '.ini': 'text/plain'}
    names = {}; done = threading.Event(); report = None
    def log_message(self, *a): pass
    def find(self, path):  # names only, never paths; case-insensitive like Windows
        p = [q for q in path.split('/') if q]
        if not p or (len(p) == 1 and p[0] in ('index.html', 'main.js', 'sim.js', 'render.js')): return os.path.join(ROOT, 'engine', p[0] if p else 'index.html')
        if len(p) != 3 or p[0] != 'data': return None
        if p[1] == 'tuning': d, want = X + '/Data.mgf', 'td' + p[2].lower()
        elif p[1] in self.DIRS and p[2].lower().endswith(self.DIRS[p[1]][1]): d, want = self.DIRS[p[1]][0], p[2].lower()
        else: return None
        if d not in self.names: self.names[d] = {n.lower(): os.path.join(d, n) for n in os.listdir(d)}
        return self.names[d].get(want)
    def send(self, code, body=b'', kind='text/plain'):
        self.send_response(code); self.send_header('Content-Type', kind); self.send_header('Content-Length', str(len(body))); self.send_header('Cache-Control', 'no-cache'); self.end_headers(); self.wfile.write(body)
    def do_GET(self):
        f = self.find(urllib.parse.unquote(urllib.parse.urlparse(self.path).path))
        if not f or not os.path.isfile(f): return self.send(404, b'Not found')
        self.send(200, open(f, 'rb').read(), self.TYPES.get(os.path.splitext(f)[1], 'application/octet-stream'))
    def do_POST(self):
        n = int(self.headers.get('Content-Length', 0))
        if self.path != '/report' or n > 1 << 20: return self.send(404)
        Handler.report = self.rfile.read(n).decode(); self.send(204); self.done.set()

def main():
    a = argparse.ArgumentParser(description=__doc__.split('\n')[0]); a.add_argument('--game'); a.add_argument('--port', type=int, default=8321); a.add_argument('--no-browser', action='store_true'); a.add_argument('--rebuild', action='store_true'); a = a.parse_args()
    game = a.game or next((g for g in GUESS if os.path.exists(os.path.join(g, 'Battleship2.exe'))), None)
    if not game or not os.path.exists(os.path.join(game, 'Battleship2.exe')): sys.exit('Game not found. Use: play.py --game "folder that contains Battleship2.exe"')
    prepare(game, a.rebuild); s = http.server.ThreadingHTTPServer(('127.0.0.1', a.port), Handler); url = f'http://127.0.0.1:{a.port}/'
    print(f'Open {url} to play. Press Ctrl+C here to stop.')
    if not a.no_browser: webbrowser.open(url)
    try: s.serve_forever()
    except KeyboardInterrupt: pass

if __name__ == '__main__': main()
