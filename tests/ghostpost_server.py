"""Loopback-only TLS NNTP and proxy fixture for the GhostPost UI test."""
import ipaddress
import json
import os
from pathlib import Path
import socketserver
import ssl
import subprocess
import sys

root = Path(sys.argv[1])
config = root / "openssl.cnf"
config.write_text("""[req]
prompt=no
distinguished_name=dn
x509_extensions=extensions
[dn]
CN=localhost
[extensions]
basicConstraints=critical,CA:TRUE
subjectAltName=DNS:localhost,IP:127.0.0.1
""")
subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
                "-config", str(config), "-keyout", str(root / "key.pem"), "-out", str(root / "cert.pem")],
               check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
context.load_cert_chain(str(root / "cert.pem"), str(root / "key.pem"))


class Peer(socketserver.StreamRequestHandler):
    def handle(self):
        self.request.settimeout(6)
        # Peek without consuming the TLS ClientHello on the direct route.
        import socket
        first = self.request.recv(1, socket.MSG_PEEK)
        route = "direct"
        if first == b'\x05':
            route = "socks5"
            self.rfile.read(1)
            self.rfile.read(self.rfile.read(1)[0])
            self.wfile.write(b'\x05\x00')
            ver, command, _, atyp = self.rfile.read(4)
            assert (ver, command) == (5, 1)
            if atyp == 3:
                target = self.rfile.read(self.rfile.read(1)[0]).decode()
                assert target in ("localhost", "127.0.0.1")
            else:
                assert ipaddress.ip_address(self.rfile.read({1:4, 4:16}[atyp])).is_loopback
            self.rfile.read(2)
            self.wfile.write(b'\x05\x00\x00\x01\x7f\x00\x00\x01\x00\x00')
        elif first == b'C':
            route = "http"
            assert self.rfile.readline().startswith(b'CONNECT 127.0.0.1:')
            while self.rfile.readline().strip():
                pass
            self.wfile.write(b'HTTP/1.1 200 Connection established\r\n\r\n')
        with context.wrap_socket(self.request, server_side=True) as channel:
            f = channel.makefile("rwb", buffering=0)
            f.write(b"200 loopback fixture\r\n")
            assert f.readline() == b"POST\r\n"
            f.write(b"340 proceed\r\n")
            lines = []
            while True:
                line = f.readline()
                if line == b".\r\n":
                    break
                if not line:
                    return
                lines.append(line)
            (root / "received.tmp").write_text(json.dumps({"route": route, "wire": b"".join(lines).decode()}))
            os.replace(root / "received.tmp", root / "received.json")
            if b"Subject: Decline fixture\r\n" in lines:
                f.write(b"441 test rejection\r\n")
            elif b"Subject: Disconnect fixture\r\n" not in lines:
                f.write(b"240 accepted <fixture@localhost.invalid>\r\n")


with socketserver.ThreadingTCPServer(("127.0.0.1", 0), Peer) as server:
    print(server.server_address[1], flush=True)
    server.serve_forever()
