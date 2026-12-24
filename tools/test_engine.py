"""Run the engine in headless Firefox. Usage: test_engine.py OUT_DIR NAME=QUERY ...
Example: test_engine.py /tmp/shots 'win=bot=1&until=900'  (runs in parallel)"""
import concurrent.futures as cf, importlib.util, json, os, shutil, subprocess, sys, tempfile, threading, time, http.server
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); sp = importlib.util.spec_from_file_location('play', R + '/play.py'); play = importlib.util.module_from_spec(sp); sp.loader.exec_module(play)

def one(out, spec):
    name, q = spec.split('=', 1)
    class H(play.Handler):
        done = threading.Event(); hold = threading.Event()
        def do_GET(self):
            if self.path == '/hold': self.done.wait(100); time.sleep(.3); return self.send(404)
            if self.path.startswith('/?'):  # delay the load event so the picture is taken after the test
                return self.send(200, open(R + '/engine/index.html', 'rb').read().replace(b'<canvas id="view">', b'<img hidden src="/hold"><canvas id="view">'), 'text/html; charset=utf-8')
            super().do_GET()
        def do_POST(self): H.report = self.rfile.read(int(self.headers['Content-Length'])).decode(); self.send(204); self.done.set()
    s = http.server.ThreadingHTTPServer(('127.0.0.1', 0), H); threading.Thread(target=s.serve_forever, daemon=True).start(); prof = tempfile.mkdtemp()
    try:
        p = subprocess.run(['firefox', '--headless', '--no-remote', '--profile', prof, '--window-size=1280,720', '--screenshot', f'{out}/{name}.png', f'http://127.0.0.1:{s.server_port}/?test=1&{q}'], capture_output=True, text=True, timeout=110)
        return name, H.report or p.stderr[-800:]
    except subprocess.TimeoutExpired: return name, 'timed out; report ' + str(H.report)
    finally: s.shutdown(); shutil.rmtree(prof, ignore_errors=True)

if __name__ == '__main__':
    os.makedirs(sys.argv[1], exist_ok=True)
    with cf.ThreadPoolExecutor(4) as e:
        for n, r in e.map(lambda q: one(sys.argv[1], q), sys.argv[2:]): print('##', n, r)
