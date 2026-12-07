"""웹 빌드 폴더를 로컬 HTTP 로 띄운다. 모든 응답에 Cache-Control: no-store 를 붙여 다시 빌드한 wasm·js·data 를 브라우저가 늘 새로 받게 한다.

    python Tools/serve_web.py [포트] [-d 폴더]   기본: 8000, 현재 폴더
"""

import argparse
import functools
import http.server
import webbrowser


class NoCacheHandler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {
        **http.server.SimpleHTTPRequestHandler.extensions_map,
        ".wasm": "application/wasm",
        ".js": "application/javascript",
        ".data": "application/octet-stream",
    }

    def end_headers(self):
        self.send_header("Cache-Control", "no-store")
        super().end_headers()


def main():
    parser = argparse.ArgumentParser(description="캐시를 끈 로컬 웹 서버")
    parser.add_argument("port", type=int, nargs="?", default=8000)
    parser.add_argument("-d", "--directory", default=".")
    parser.add_argument("--open", default="", help="바인딩 뒤 기본 브라우저로 열 URL")
    args = parser.parse_args()

    handler = functools.partial(NoCacheHandler, directory=args.directory)
    with http.server.ThreadingHTTPServer(("", args.port), handler) as httpd:
        print(f"Serving {args.directory} on port {args.port} (no-store)", flush=True)
        if args.open:
            webbrowser.open(args.open)
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
