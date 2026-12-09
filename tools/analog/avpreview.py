#!/usr/bin/env python3
"""avpreview: live preview monitor on this computer for the goggles' analog receiver.

Starts `avlive` on the goggles (over the SSH helper) with AVLIVE_STREAM=1, reads its frames
("AVF0", u16 w, u16 h, w*h grey bytes) and serves them as an MJPEG page at http://localhost:PORT/.
The goggles keep drawing on their own screen as well. Stopping this server closes the stream; avlive
then exits and restores the goggles' registers.

usage: avpreview.py GSSH [PORT [PIN [SIGN]]]
"""
import http.server, io, os, signal, socketserver, subprocess, sys, threading, time

from PIL import Image, ImageDraw

GSSH = sys.argv[1]
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 8765
PIN = sys.argv[3] if len(sys.argv) > 3 else "0x8888c862"
SIGN = sys.argv[4] if len(sys.argv) > 4 else "-1"
OUT = (960, 720)

latest = {"jpg": None, "n": 0, "fps": 0.0, "status": "starting"}
cond = threading.Condition()


def reader():
    while True:
        cmd = f"killall -TERM avlive 2>/dev/null; sleep 1; cd /tmp/wo && AVLIVE_STREAM=1 ./avlive {PIN} {SIGN} 86400 2>/tmp/wo/preview.log"
        p = subprocess.Popen([GSSH, cmd], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, bufsize=0)
        latest["status"] = "locking"
        buf = b""; t0 = time.time(); cnt = 0
        while True:
            chunk = p.stdout.read(65536)
            if not chunk:
                break
            buf += chunk
            while True:
                i = buf.find(b"AVF0")
                if i < 0:
                    buf = buf[-3:]
                    break
                if len(buf) < i + 8:
                    buf = buf[i:]
                    break
                w = buf[i + 4] | buf[i + 5] << 8
                h = buf[i + 6] | buf[i + 7] << 8
                if not (0 < w <= 256 and 0 < h <= 1024):
                    buf = buf[i + 4:]
                    continue
                end = i + 8 + w * h
                if len(buf) < end:
                    buf = buf[i:]
                    break
                img = Image.frombytes("L", (w, h), buf[i + 8:end]).resize(OUT, Image.BILINEAR)
                buf = buf[end:]
                cnt += 1
                now = time.time()
                if now - t0 >= 1:
                    latest["fps"] = cnt / (now - t0); t0 = now; cnt = 0
                d = ImageDraw.Draw(img)
                d.text((8, 6), f"goggles RX  {latest['fps']:4.1f} fps", fill=255)
                b = io.BytesIO(); img.save(b, "JPEG", quality=85)
                with cond:
                    latest["jpg"] = b.getvalue(); latest["n"] += 1; latest["status"] = "live"
                    cond.notify_all()
        p.wait()
        latest["status"] = "reconnecting"
        time.sleep(2)


PAGE = b"""<!doctype html><html><head><title>Goggles RX preview</title>
<style>html,body{margin:0;height:100%;background:#000;display:flex;align-items:center;justify-content:center}
img{max-width:100vw;max-height:100vh;aspect-ratio:4/3;image-rendering:auto}</style></head>
<body><img src="/stream" alt="goggles analog preview"></body></html>"""


class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_GET(self):
        if self.path == "/":
            self.send_response(200); self.send_header("Content-Type", "text/html"); self.end_headers()
            self.wfile.write(PAGE); return
        if self.path == "/status":
            self.send_response(200); self.send_header("Content-Type", "text/plain"); self.end_headers()
            self.wfile.write(f"{latest['status']} frames {latest['n']} fps {latest['fps']:.1f}\n".encode()); return
        if self.path != "/stream":
            self.send_error(404); return
        self.send_response(200)
        self.send_header("Content-Type", "multipart/x-mixed-replace; boundary=frame")
        self.send_header("Cache-Control", "no-cache")
        self.end_headers()
        seen = -1
        try:
            while True:
                with cond:
                    cond.wait_for(lambda: latest["n"] != seen, timeout=5)
                    jpg, seen = latest["jpg"], latest["n"]
                if jpg is None:
                    continue
                self.wfile.write(b"--frame\r\nContent-Type: image/jpeg\r\nContent-Length: " + str(len(jpg)).encode() + b"\r\n\r\n" + jpg + b"\r\n")
        except (BrokenPipeError, ConnectionResetError):
            pass


class S(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True


def shutdown(signum, frame):
    # the goggles-side viewer does not always see the SSH channel close: stop it explicitly (it then restores
    # the receive LO and frame timing registers)
    try:
        subprocess.run([GSSH, "killall -TERM avlive"], timeout=15, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    finally:
        os._exit(0)


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, shutdown)
    signal.signal(signal.SIGINT, shutdown)
    threading.Thread(target=reader, daemon=True).start()
    print(f"preview on http://localhost:{PORT}/", flush=True)
    S(("127.0.0.1", PORT), H).serve_forever()
