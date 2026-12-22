import hashlib
import json
import shutil
import sys
import tempfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path


def main():
    if len(sys.argv) != 2:
        sys.exit('Usage: python3 tools/discover_demo.py "/path/to/your.mp3"')
    track = Path(sys.argv[1]).resolve()
    if not track.is_file() or track.suffix.lower() != ".mp3":
        sys.exit("Select one MP3 file you have permission to use.")
    token = hashlib.sha256(track.read_bytes()).hexdigest()

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path != "/" + token:
                self.send_error(404)
                return
            with track.open("rb") as audio:
                self.send_response(200)
                self.send_header("Content-Type", "audio/mpeg")
                self.send_header("Content-Length", str(track.stat().st_size))
                self.end_headers()
                shutil.copyfileobj(audio, self.wfile)

    with ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
        catalog = {
            "tracks": [{
                "title": track.stem,
                "id": token,
                "versionId": "1",
                "artist": "Local demo",
                "tags": ["party"],
                "asset": f"http://127.0.0.1:{server.server_port}/{token}",
            }],
            "charts": [{"label": "Demo chart", "trackIds": [token]}],
        }
        with tempfile.TemporaryDirectory() as folder:
            file = Path(folder) / "demo.json"
            file.write_text(json.dumps(catalog), encoding="utf-8")
            print(f"Discover → Open catalog… → {file}", flush=True)
            try:
                server.serve_forever()
            except KeyboardInterrupt:
                pass


if __name__ == "__main__":
    main()
