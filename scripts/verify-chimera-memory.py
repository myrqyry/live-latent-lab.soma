#!/usr/bin/env python3
"""Opt-in real Chimera memory smoke test. No downloads or user databases."""
import argparse
import json
import math
import os
from pathlib import Path
import secrets
import socket
import subprocess
import tempfile
import time
import urllib.error
import urllib.request


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--chimera", type=Path, required=True)
    parser.add_argument("--embedding-model", type=Path, required=True)
    parser.add_argument("--native-client", type=Path, help="Built soma-memory-test executable")
    args = parser.parse_args()
    binary, model = args.chimera.resolve(strict=True), args.embedding_model.resolve(strict=True)
    env = dict(os.environ)
    env.pop("CHIMERA_API_KEY", None)
    # The token is an ephemeral test credential, not a user secret.
    token = secrets.token_hex(24)
    class NoRedirect(urllib.request.HTTPRedirectHandler):
        def redirect_request(self, req, fp, code, msg, headers, newurl):
            return None

    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}), NoRedirect())
    with tempfile.TemporaryDirectory(prefix="soma-chimera-") as temporary:
        root = Path(temporary)
        db = root / "memory.sqlite"
        sight = root / "sight.txt"
        sound = root / "sound.txt"
        sight.write_text("OBS visual tracking detects moving hands and facial landmarks.\n")
        sound.write_text("Sound transcribes speech and synthesizes voices from audio.\n")

        def cli(*parts):
            return subprocess.run(
                [str(binary), *map(str, parts), "--db", str(db), "-t", "2", "--gpu-layers", "0"],
                check=True, capture_output=True, text=True, timeout=60, env=env, cwd=root
            ).stdout

        cli("index", "create", "-n", "soma_test", "-e", model)
        cli("index", "ingest", "-n", "soma_test", "-f", sight, "-f", sound)
        result = cli("search", "-n", "soma_test", "-q", "speech transcription and voice synthesis",
                     "-k", "2", "--mode", "semantic")
        if "#1" not in result or str(sound) not in result.split("#2")[0]:
            raise RuntimeError("Unexpected CLI semantic ranking")
        print("CLI ingest and semantic retrieval: PASS", flush=True)

        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        base = f"http://127.0.0.1:{port}"

        def request(path, body=None, key=token):
            headers = {"Content-Type": "application/json"}
            if key is not None:
                headers["Authorization"] = "Bearer " + key
            req = urllib.request.Request(base + path, headers=headers,
                        data=None if body is None else json.dumps(body).encode())
            with opener.open(req, timeout=30) as response:
                return json.load(response)

        with (root / "server.log").open("w+") as log:
            process = subprocess.Popen(
                [str(binary), "serve", "-m", str(model), "--alias", "soma-embed",
                 "--embeddings", "--enable-rag", str(model), "--rag-db", str(db),
                 "--host", "127.0.0.1", "--port", str(port), "-c", "1024",
                 "-t", "2", "--gpu-layers", "0", "--api-key", token],
                env=env, cwd=root, stdout=log, stderr=subprocess.STDOUT
            )
            try:
                deadline = time.monotonic() + 30
                while time.monotonic() < deadline:
                    if process.poll() is not None:
                        raise RuntimeError(f"Server exited: {process.returncode}")
                    try:
                        request("/health", key=None)
                        break
                    except (urllib.error.URLError, TimeoutError):
                        time.sleep(0.2)
                else:
                    raise RuntimeError("Server health timeout")
                for path, body in [
                    ("/v1/models", None), ("/v1/vector_stores", None),
                    ("/v1/embeddings", {"model": "soma-embed", "input": "fixture"}),
                ]:
                    for key in (None, "incorrect-fixture-key"):
                        try:
                            request(path, body, key)
                        except urllib.error.HTTPError as exc:
                            if exc.code != 401:
                                raise
                        else:
                            raise RuntimeError(f"Unauthorized request accepted: {path}")
                print("Explicit API key enforcement: PASS", flush=True)
                if args.native_client:
                    subprocess.run([str(args.native_client.resolve(strict=True)), str(port)],
                                   env={**env, "SOMA_TEST_KEY": token}, check=True, timeout=240)

                vector = request("/v1/embeddings", {
                    "model": "soma-embed", "input": "visual tracking"
                })["data"][0]["embedding"]
                if not vector or not all(math.isfinite(x) for x in vector):
                    raise RuntimeError("Invalid embedding")
                print(f"Embedding: {len(vector)} finite dimensions", flush=True)
                hits = request("/v1/vector_stores/soma_test/search", {
                    "query": "hand tracking and facial landmarks", "k": 2, "mode": "hybrid"
                })["data"]
                if not hits or hits[0]["source_uri"] != str(sight):
                    raise RuntimeError("Unexpected HTTP hybrid ranking")
                print("HTTP retrieval of CLI-persisted data: PASS", flush=True)
                request("/v1/vector_stores/soma_test/files", {
                    "text": "HyperShader renders fragment shader effects.", "source_uri": "http-fixture"
                })
            finally:
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=10)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait()
        result = cli("search", "-n", "soma_test", "-q", "fragment shader effects",
                     "-k", "2", "--mode", "hybrid")
        if "http-fixture" not in result.split("#2")[0]:
            raise RuntimeError("HTTP ingest did not persist")
        print("HTTP ingest persisted across process exit: PASS", flush=True)


if __name__ == "__main__":
    main()
