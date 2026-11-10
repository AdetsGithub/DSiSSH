"""Accept connections without an SSH banner, to exercise cancellation/timeouts."""
import socket
import threading

def hold(connection):
    with connection:
        try:
            while connection.recv(4096):
                pass
        except ConnectionError:
            pass

with socket.socket() as server:
    server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server.bind(('127.0.0.1', 2224))
    server.listen()
    open('/work/local/idle-ready', 'w').close()
    while True:
        connection, _ = server.accept()
        threading.Thread(target=hold, args=(connection,), daemon=True).start()
