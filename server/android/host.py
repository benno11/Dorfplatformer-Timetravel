#!/usr/bin/env python3
"""Run the TimeTravel server, HTTPS proxy and official Playit daemon together."""
import argparse
import contextlib
import fcntl
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import time
from urllib.parse import urlsplit
from urllib.request import urlopen

ROOT = Path(__file__).resolve().parents[2]

def arguments(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--data", type=Path, required=True)
    p.add_argument("--port", type=int, default=8080)
    p.add_argument("--admin-port", type=int, default=8081)
    p.add_argument("--local-only", action="store_true")
    p.add_argument("--public-url", default="")
    p.add_argument("--tls-port", type=int, default=8443)
    p.add_argument("--tls-cert", type=Path)
    p.add_argument("--tls-key", type=Path)
    p.add_argument("--playit-file", type=Path)
    p.add_argument("--playitd", default="playitd")
    a = p.parse_args(argv)
    ports = [a.port, a.admin_port] + ([] if a.local_only else [a.tls_port])
    if len(set(ports)) != len(ports) or not all(1024 <= n <= 65535 for n in ports):
        p.error("Use distinct ports from 1024 through 65535.")
    if not a.local_only:
        try:
            u = urlsplit(a.public_url)
            host = u.hostname or ""
            valid = (u.scheme == "https" and re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9.-]*", host)
                     and "." in host and u.username is None and u.password is None
                     and u.path in ("", "/") and not u.query and not u.fragment
                     and (u.port is None or 1 <= u.port <= 65535))
        except ValueError:
            valid = False
        if not valid:
            p.error("Public mode requires an HTTPS origin URL without a path or credentials.")
        if not a.tls_cert or not a.tls_key:
            p.error("Public mode requires a certificate chain and its private key.")
    return a

def private_dir(path):
    path.mkdir(parents=True, exist_ok=True, mode=0o700)
    if path.is_symlink() or not path.is_dir():
        raise ValueError(f"Not a private directory: {path}")
    path.chmod(0o700)
    return path.resolve()

def private_file(path):
    if path.is_symlink() or not path.is_file() or path.stat().st_size == 0:
        raise ValueError(f"Missing, empty or symlinked authentication file: {path}")
    path.chmod(0o600)
    return path.resolve()

def executable(name):
    result = shutil.which(name)
    if not result and name == "playitd" and Path("/opt/playit/playitd").is_file():
        result = "/opt/playit/playitd"
    if not result:
        raise ValueError(f"Executable not found: {name}")
    return result

def caddyfile(a, cert, key):
    host = urlsplit(a.public_url).hostname
    return ("{\n admin off\n auto_https disable_redirects\n}\n"
            f"https://{host}:{a.tls_port} {{\n"
            " bind 127.0.0.1\n"
            f" tls {json.dumps(str(cert))} {json.dumps(str(key))}\n"
            f" reverse_proxy 127.0.0.1:{a.port}\n"
            "}\n")

def commands(a, data):
    env = os.environ.copy()
    for name in ("ADMIN_KEY", "ADMIN_KEY_FILE", "PROJECT3D_MAZE_KEY",
                 "PROJECT3D_MAZE_DATABASE", "SERVER_UPDATE_COMMAND", "PUBLIC_URL",
                 "SECRET_KEY", "PLAYIT_SECRET"):
        env.pop(name, None)
    env["PYTHONUNBUFFERED"] = "1"
    auth = private_dir(data / "auth")
    releases = private_dir(data / "releases")
    for filename in ("game.sqlite3", "admin-key", "project3d-signing.pem",
                     "project3d-signing.sqlite3"):
        path = data / filename
        if path.exists() or path.is_symlink():
            private_file(path)
    server = [sys.executable, str(ROOT / "server/game_server.py"),
              "--host", "127.0.0.1", "--port", str(a.port),
              "--admin-port", str(a.admin_port), "--database", str(data / "game.sqlite3"),
              "--admin-key-file", str(data / "admin-key"),
              "--releases", str(releases), "--server-update-command", "",
              "--public-url", "" if a.local_only else a.public_url.rstrip("/")]
    if a.local_only:
        return [("game", server)], env
    playit_file = private_file(a.playit_file or auth / "playit.toml")
    cert = private_file(a.tls_cert)
    key = private_file(a.tls_key)
    caddy = executable("caddy")
    agent = executable(a.playitd)
    config = data / "Caddyfile"
    temp = data / ".Caddyfile.tmp"
    with temp.open("x", encoding="utf-8") as out:
        out.write(caddyfile(a, cert, key))
    temp.replace(config)
    return [("game", server),
            ("https", [caddy, "run", "--config", str(config), "--adapter", "caddyfile"]),
            ("playit", [agent, "--secret-path", str(playit_file),
                        "--socket-path", str(data / "playit.sock")])], env

def health(port, process, timeout=30):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError("Game server exited before becoming ready.")
        try:
            with urlopen(f"http://127.0.0.1:{port}/health", timeout=1) as response:
                if response.status == 200:
                    return
        except OSError:
            pass
        time.sleep(0.25)
    raise RuntimeError("Game server health check timed out.")

def stop(children):
    for _, process in reversed(children):
        if process.poll() is None:
            with contextlib.suppress(ProcessLookupError):
                process.terminate()
    for _, process in reversed(children):
        try:
            process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()

def run(a):
    os.umask(0o077)
    data = private_dir(a.data)
    with (data / "host.lock").open("a") as stream:
        try:
            fcntl.flock(stream, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise RuntimeError("Another Android server host is already running.")
        children = []
        previous = {}
        def request_stop(*_):
            raise KeyboardInterrupt
        for signum in (signal.SIGINT, signal.SIGTERM):
            previous[signum] = signal.signal(signum, request_stop)
        try:
            plan, env = commands(a, data)
            for name, command in plan:
                print(f"Starting {name}...", flush=True)
                process = subprocess.Popen(command, cwd=ROOT, env=env)
                children.append((name, process))
                if name == "game":
                    health(a.port, process)
            print(f"Local admin dashboard: http://127.0.0.1:{a.admin_port}", flush=True)
            print("Ctrl+C stops all services. Authentication files stay on disk.", flush=True)
            while True:
                for name, process in children:
                    if process.poll() is not None:
                        raise RuntimeError(f"{name} exited with code {process.returncode}; stopping stack.")
                time.sleep(1)
        except KeyboardInterrupt:
            print("Stopping server...", flush=True)
        finally:
            stop(children)
            for signum, handler in previous.items():
                signal.signal(signum, handler)

if __name__ == "__main__":
    try:
        run(arguments())
    except (OSError, ValueError, RuntimeError) as error:
        print(f"Android server host: {error}", file=sys.stderr)
        sys.exit(1)
