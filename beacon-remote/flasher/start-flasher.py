#!/usr/bin/env python3
"""Opens the flasher page in your browser. Browsers only allow USB access from a web address, so this serves the folder on this computer only."""
import functools, http.server, os, threading, webbrowser
here = os.path.dirname(os.path.abspath(__file__))
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 8761), functools.partial(http.server.SimpleHTTPRequestHandler, directory=here))
print("Flasher page: http://127.0.0.1:8761   (use Chrome or Edge; close this window when finished)")
threading.Timer(1, lambda: webbrowser.open("http://127.0.0.1:8761")).start()
try: srv.serve_forever()
except KeyboardInterrupt: pass
