"""Run the Desktop Qt redirect checks with three loopback TLS origins."""
import argparse
import os
from pathlib import Path
import ssl
import subprocess
import tempfile
import threading
import time
from contextlib import ExitStack
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlsplit


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("executable")
    parser.add_argument("--openssl", default="openssl")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp, ExitStack() as stack:
        root = Path(tmp)
        cert, key = root / "cert.pem", root / "key.pem"
        subprocess.run([args.openssl, "req", "-x509", "-newkey", "rsa:2048",
                        "-nodes", "-days", "1", "-subj", "/CN=localhost",
                        "-addext", "subjectAltName=DNS:localhost", "-keyout", key,
                        "-out", cert], check=True, stderr=subprocess.DEVNULL)
        tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        tls.load_cert_chain(cert, key)
        origins = []

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def do_GET(self):
                path = urlsplit(self.path).path
                with (root / "hits").open("a") as log:
                    print(self.server.server_port, path, bool(self.headers.get("Referer")), file=log)
                routes = {"/relative": "/body", "/cross": origins[1] + "/next?secret=MARKER",
                          "/next": origins[2] + "/body?secret=MARKER", "/loop": "/loop",
                          "/downgrade": "http://localhost/body", "/userinfo": "https://user@localhost/body",
                          "/fragment": "/body#secret", "/badcert": origins[1].replace("localhost", "127.0.0.1") + "/body"}
                if path.startswith("/slow"):
                    time.sleep(11)
                    routes["/slow1"] = "/slow2"
                if path in routes:
                    self.send_response(302)
                    self.send_header("Location", routes[path])
                    self.end_headers()
                else:
                    self.send_response(200)
                    self.end_headers()
                    try:
                        self.wfile.write((root / "body").read_bytes())
                    except ConnectionError:
                        # Timeout and size-limit checks deliberately abort the socket.
                        pass

        for _ in range(3):
            server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
            server.socket = tls.wrap_socket(server.socket, server_side=True)
            origins.append(f"https://localhost:{server.server_port}")
            threading.Thread(target=server.serve_forever, daemon=True).start()
            stack.callback(server.server_close)
            stack.callback(server.shutdown)
        env = dict(os.environ, BIMERON_VISUAL_CHECK_LOCAL_CA=str(cert),
                   BIMERON_REDIRECT_FIXTURE=str(root), BIMERON_REDIRECT_ORIGINS=" ".join(origins))
        env.setdefault("QT_QPA_PLATFORM", "offscreen")
        subprocess.run([args.executable, "--visual-check", "--xray-redirect-test"], env=env,
                       check=True, timeout=240)


if __name__ == "__main__":
    main()
