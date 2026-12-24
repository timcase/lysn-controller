#!/usr/bin/env python3
"""Controlled HTTPS update server with fault injection, for testing.

    server.py CERT KEY DIRECTORY [PORT]

Files are served from DIRECTORY. A path prefix injects a fault:
    /cut/FILE    send half the file, then drop the connection
    /stall/FILE  send half the file, then go silent
"""
import functools
import http.server
import os
import socket
import ssl
import sys
import time


class Handler(http.server.SimpleHTTPRequestHandler):
    def do_GET(self):
        parts = self.path.lstrip('/').split('/', 1)
        if len(parts) != 2 or parts[0] not in ('cut', 'stall'):
            return super().do_GET()

        path = self.translate_path('/' + parts[1])
        with open(path, 'rb') as file:
            data = file.read()

        self.send_response(200)
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data[:len(data) // 2])
        self.wfile.flush()

        if parts[0] == 'stall':
            time.sleep(60)
        self.close_connection = True
        self.connection.shutdown(socket.SHUT_RDWR)


def main():
    cert, key, directory = sys.argv[1:4]
    port = int(sys.argv[4]) if len(sys.argv) > 4 else 8443
    server = http.server.ThreadingHTTPServer(
        ('0.0.0.0', port),
        functools.partial(Handler, directory=directory))
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(cert, key)
    server.socket = context.wrap_socket(server.socket, server_side=True)
    server.serve_forever()


if __name__ == '__main__':
    main()
