"""Relay to the test sshd, refusing the first reconnect before the SSH banner."""

import socket
import socketserver
import threading
from itertools import count
from pathlib import Path


def relay(source, destination):
    try:
        while data := source.recv(8192):
            destination.sendall(data)
    except OSError:
        pass
    finally:
        try:
            destination.shutdown(socket.SHUT_WR)
        except OSError:
            pass


class Connection(socketserver.BaseRequestHandler):
    def handle(self):
        if next(self.server.connections) == 2:
            self.request.settimeout(2)
            self.request.recv(256)
            self.request.sendall(b"Not allowed at this time\r\n")
            return
        with socket.create_connection(("127.0.0.1", 2232)) as upstream:
            sender = threading.Thread(target=relay, args=(self.request, upstream), daemon=True)
            sender.start()
            relay(upstream, self.request)


class Gateway(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True


with Gateway(("127.0.0.1", 2233), Connection) as server:
    server.connections = count(1)
    Path("local/ssh-reconnect-ready").touch()
    server.serve_forever()
