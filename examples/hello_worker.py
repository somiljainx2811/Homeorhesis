#!/usr/bin/env python3
"""hello_worker.py - the minimal example of a Code-Based Mode node.

Point a node's Command at this file (e.g. "python hello_worker.py")
and Working Directory at this examples/ folder, then hit Start. It
reads the two environment variables the process supervisor injects,
prints a startup line (which shows up in the inspector's OUTPUT log),
and runs a trivial zero-dependency HTTP server so there's a real port
listening - crash it from a terminal (Ctrl+C won't work since stdin
isn't forwarded; use the node's own Stop button, or kill it from your
OS task manager to see the "process exited on its own" -> Crashed path)
to see homeorhesis notice on its own.

No third-party dependencies - only the Python standard library, so
this runs anywhere Python itself runs.
"""

import os
import time
from http.server import BaseHTTPRequestHandler, HTTPServer

node_id = os.environ.get("DSSIM_NODE_ID", "?")
port = int(os.environ.get("DSSIM_NODE_PORT", "0") or 0)

print(f"[hello_worker] starting - node_id={node_id} port={port}")


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200)
        self.send_header("Content-Type", "text/plain")
        self.end_headers()
        self.wfile.write(f"hello from node {node_id}\n".encode())

    def log_message(self, fmt, *args):
        # Route access logs through print() so they land in homeorhesis's
        # captured OUTPUT panel instead of only going to stderr.
        print(f"[hello_worker] {fmt % args}")


if port > 0:
    server = HTTPServer(("127.0.0.1", port), Handler)
    print(f"[hello_worker] listening on http://127.0.0.1:{port}")
    heartbeat_at = time.time()
    server.timeout = 1.0
    while True:
        server.handle_request()
        if time.time() - heartbeat_at > 10:
            print("[hello_worker] still alive")
            heartbeat_at = time.time()
else:
    # No port assigned (started without going through homeorhesis) - just
    # heartbeat so there's still something to see in the log.
    print("[hello_worker] no DSSIM_NODE_PORT set - heartbeating only")
    while True:
        time.sleep(5)
        print("[hello_worker] still alive")
