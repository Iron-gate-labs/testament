#!/usr/bin/env python3
"""Loopback IMAP IDLE fixture. Uses a disposable localhost certificate only."""
import socket
import ssl
import subprocess
import sys
import tempfile
from pathlib import Path
from threading import Thread


def serve(context, idle):
    listener = socket.socket()
    listener.bind(("127.0.0.1", 0))
    listener.listen()
    listener.settimeout(12)
    port = listener.getsockname()[1]

    def exchange():
        raw, _ = listener.accept()
        raw.settimeout(8)
        with context.wrap_socket(raw, server_side=True) as sock, sock.makefile("rb") as lines:
            sock.sendall(b"* OK IMAP fixture\r\n")
            for line in lines:
                pieces = line.strip().split(b" ", 1)
                if len(pieces) < 2:
                    continue
                tag, command = pieces
                verb = command.split()[0].upper()
                ok = tag + b" OK completed\r\n"
                if verb == b"CAPABILITY":
                    caps = b" IDLE" if idle else b""
                    sock.sendall(b"* CAPABILITY IMAP4rev1" + caps + b"\r\n" + ok)
                elif verb in (b"LOGIN", b"SELECT"):
                    prefix = b"* 1 EXISTS\r\n* OK [UIDVALIDITY 7]\r\n" if verb == b"SELECT" else b""
                    sock.sendall(prefix + ok)
                elif verb == b"IDLE" and idle:
                    sock.sendall(b"+ idling\r\n")
                    sock.sendall(b"* 2 EXISTS\r\n")
                    done = lines.readline()
                    if done.strip().upper() != b"DONE":
                        sock.sendall(tag + b" BAD expected DONE\r\n")
                        return
                    sock.sendall(ok)
                elif verb == b"LOGOUT":
                    sock.sendall(b"* BYE\r\n" + ok)
                    return
                else:
                    sock.sendall(tag + b" BAD unsupported\r\n")

    worker = Thread(target=exchange, daemon=True)
    worker.start()
    return listener, port, worker


def main():
    executable = sys.argv[1]
    with tempfile.TemporaryDirectory() as name:
        cert, key = Path(name) / "tls.pem", Path(name) / "key.pem"
        subprocess.run(
            ["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
             "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost",
             "-keyout", key, "-out", cert],
            check=True, capture_output=True)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(cert, key)
        for mode, idle in (("idle", True), ("idle-unsupported", False)):
            listener, port, worker = serve(context, idle)
            result = subprocess.run(
                [executable, "--mail-transport", "localhost", str(port), mode, cert.read_text()],
                timeout=20)
            worker.join(8)
            listener.close()
            if result.returncode != 0:
                raise SystemExit(f"FAIL {mode}")
            print(f"PASS {mode}", flush=True)


if __name__ == "__main__":
    main()
