"""Read-only public level snapshot and maintenance HTTP service."""
import argparse
from contextlib import contextmanager, closing
from http.server import ThreadingHTTPServer
import logging
import os
from pathlib import Path
import re
import sqlite3
import tempfile
import threading
import time
from urllib.parse import parse_qs, urlsplit

from game_server import ApiError, Handler, Store, LEVEL_ID, client_build_id

MESSAGE = "The main server is under maintenance. Please try again later."
PAGE = ("<!doctype html><html lang='en'><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width, initial-scale=1'>"
        "<title>Server maintenance</title><h1>Main server under maintenance</h1>"
        "<p>The main server is temporarily offline. Please try again later.</p>"
        "<p>Previously published levels may still be available in the game. "
        "Sign-in, uploads, voting and account changes are unavailable.</p></html>").encode()


@contextmanager
def read_database(path):
    with closing(sqlite3.connect(Path(path).resolve().as_uri() + "?mode=ro", uri=True, timeout=10)) as db:
        db.row_factory = sqlite3.Row
        db.execute("PRAGMA query_only=ON")
        with db:
            yield db


def export_snapshot(source, destination):
    """Atomically publish public-only data. A failed export keeps the last snapshot."""
    source, destination = Path(source).resolve(), Path(destination).resolve()
    if source == destination:
        raise ValueError("Snapshot must not overwrite the primary database.")
    destination.parent.mkdir(parents=True, exist_ok=True)
    fd, name = tempfile.mkstemp(prefix=".snapshot-", dir=destination.parent)
    os.close(fd)
    try:
        with read_database(source) as primary, closing(sqlite3.connect(name)) as out:
            primary.execute("BEGIN")
            out.executescript("""
                CREATE TABLE users(id TEXT PRIMARY KEY, username TEXT NOT NULL COLLATE NOCASE);
                CREATE TABLE levels(id TEXT PRIMARY KEY,user_id TEXT NOT NULL,name TEXT NOT NULL,
                    data TEXT NOT NULL,api_version TEXT NOT NULL,uploaded_at INTEGER NOT NULL);
                CREATE INDEX levels_owner ON levels(user_id);
                CREATE TABLE level_difficulties(level_id TEXT PRIMARY KEY,difficulty INTEGER);
                CREATE TABLE level_stats(level_id TEXT PRIMARY KEY,downloads INTEGER NOT NULL);
                CREATE TABLE level_vote_totals(level_id TEXT PRIMARY KEY,likes INTEGER,dislikes INTEGER);
                CREATE TABLE level_download_links(level_id TEXT PRIMARY KEY,link_id TEXT UNIQUE);
                CREATE TABLE client_version_policy(id INTEGER PRIMARY KEY,minimum_build INTEGER,reason TEXT);
                CREATE TABLE blocked_versions(version_id TEXT PRIMARY KEY,reason TEXT);
            """)
            for row in primary.execute(Store.level_select_sql(
                    "levels.id,levels.name,levels.data,levels.api_version,levels.uploaded_at")):
                out.execute("INSERT OR IGNORE INTO users VALUES(?,?)", (row["username"], row["username"]))
                out.execute("INSERT INTO levels VALUES(?,?,?,?,?,?)",
                            (row["id"], row["username"], row["name"], row["data"], row["api_version"], row["uploaded_at"]))
                if row["difficulty"] is not None:
                    out.execute("INSERT INTO level_difficulties VALUES(?,?)", (row["id"], row["difficulty"]))
                out.execute("INSERT INTO level_stats VALUES(?,?)", (row["id"], row["downloads"]))
                out.execute("INSERT INTO level_vote_totals VALUES(?,?,?)", (row["id"], row["likes"], row["dislikes"]))
                out.execute("INSERT INTO level_download_links VALUES(?,?)", (row["id"], row["link_id"]))
            policy = primary.execute("SELECT minimum_build FROM client_version_policy WHERE id=1").fetchone()
            out.execute("INSERT INTO client_version_policy VALUES(1,?,?)",
                        (policy[0] if policy else 0, "Please update the game."))
            out.executemany("INSERT INTO blocked_versions VALUES(?,?)",
                            ((r[0], "Please update the game.") for r in primary.execute("SELECT version_id FROM blocked_versions")))
            out.commit()
        os.replace(name, destination)
    finally:
        if os.path.exists(name):
            os.unlink(name)


class BackupStore(Store):
    record_downloads = False

    def __init__(self, path):
        self.path = path

    def connect(self):
        return read_database(self.path)

    @staticmethod
    def level_select_sql(fields):
        return f"""SELECT {fields}, users.username,d.difficulty,links.link_id,
            COALESCE(s.downloads,0) AS downloads,COALESCE(v.likes,0) AS likes,
            COALESCE(v.dislikes,0) AS dislikes FROM levels
            JOIN users ON users.id=levels.user_id
            JOIN level_download_links links ON links.level_id=levels.id
            LEFT JOIN level_difficulties d ON d.level_id=levels.id
            LEFT JOIN level_stats s ON s.level_id=levels.id
            LEFT JOIN level_vote_totals v ON v.level_id=levels.id"""

    def levels(self, method, *args, **kwargs):
        if method != "GET":
            raise ApiError(503, MESSAGE)
        return super().levels(method, *args, **kwargs)


class MaintenanceHandler(Handler):
    def handle_api(self):
        try:
            self.close_connection = True
            path = urlsplit(self.path)
            if self.command != "GET":
                raise ApiError(503, MESSAGE)
            if path.path in ("/", "/account-manager.html", "/discover"):
                self.send(503, PAGE, "text/html; charset=utf-8", csp="default-src 'none'; frame-ancestors 'none'")
                return
            if path.path == "/health":
                self.send(200, {"status": "maintenance", "message": MESSAGE})
                return
            if path.path == "/api.json":
                self.send(200, {"maintenance": True, "message": MESSAGE, "api_version_id": 1})
                return
            match = re.fullmatch(r"/levels(?:/([A-Za-z0-9_-]{1,160})(/data)?)?\.json", path.path)
            download = re.fullmatch(r"/downloads/([a-f0-9]{32})", path.path)
            if not match and not download:
                raise ApiError(503, MESSAGE)
            store = self.server.store
            agent = self.headers.get("User-Agent", "")
            store.check_client_version(agent)
            build = client_build_id(agent)
            if download:
                data, level_id = store.download_published_level(download[1], (build or 1) if agent.startswith("DF-New/") else None)
                filename = level_id if LEVEL_ID.fullmatch(level_id) else "level"
                self.send(200, data.encode("utf-8"), "application/octet-stream", attachment=filename + ".bnnlvl")
                return
            query = parse_qs(path.query, keep_blank_values=True)
            paginated = any(k in query for k in ("page", "page_size", "filter", "q", "author"))
            def one(key, default=""):
                values = query.get(key, [default])
                if len(values) != 1:
                    raise ApiError(400, "Invalid query parameter.")
                return values[0]
            def number(key, default):
                value = one(key, str(default))
                if not re.fullmatch(r"[0-9]{1,10}", value):
                    raise ApiError(400, "Invalid pagination parameter.")
                return int(value)
            if paginated and match[1]:
                raise ApiError(400, "Pagination is only supported for level lists.")
            result = store.levels("GET", match[1], bool(match[2]), one("shallow") == "true", {}, "",
                metadata=one("metadata") == "true", client_version=build or 1,
                page=number("page", 0) if paginated else None, page_size=number("page_size", 10),
                difficulty_filter=one("filter", "all"), search=one("q"), author=one("author"))
            if paginated:
                result.update(maintenance=True, message=MESSAGE)
            self.send(200, result)
        except ApiError as error:
            self.send(error.status, {"error": {"message": error.message}, "maintenance": True})
        except (BrokenPipeError, ConnectionResetError, TimeoutError):
            return
        except sqlite3.Error:
            self.send(503, {"error": {"message": MESSAGE}, "maintenance": True})
        except Exception:
            logging.exception("Maintenance request failed")
            self.send(503, {"error": {"message": MESSAGE}, "maintenance": True})

    do_GET = do_POST = do_PUT = do_DELETE = do_PATCH = do_HEAD = do_OPTIONS = handle_api


class MaintenanceServer(ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, address, snapshot):
        self.store = BackupStore(snapshot)
        self.slots = threading.BoundedSemaphore(16)
        super().__init__(address, MaintenanceHandler)

    def process_request(self, request, client_address):
        if not self.slots.acquire(blocking=False):
            request.close()
            return
        try:
            super().process_request(request, client_address)
        except Exception:
            self.slots.release()
            raise

    def process_request_thread(self, request, client_address):
        try:
            super().process_request_thread(request, client_address)
        finally:
            self.slots.release()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("export", "sync", "serve"))
    parser.add_argument("--database", default="/data/game.sqlite3")
    parser.add_argument("--snapshot", default="/backup/levels.sqlite3")
    parser.add_argument("--host", default="0.0.0.0")
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--interval", type=int, default=60)
    args = parser.parse_args()
    if args.interval < 1:
        parser.error("Interval must be positive.")
    if args.mode == "serve":
        with MaintenanceServer((args.host, args.port), args.snapshot) as server:
            server.serve_forever()
    else:
        while True:
            try:
                export_snapshot(args.database, args.snapshot)
            except (OSError, sqlite3.Error, ValueError):
                if args.mode == "export":
                    raise
                logging.exception("Snapshot refresh failed; retaining previous snapshot")
            if args.mode == "export":
                break
            time.sleep(args.interval)


if __name__ == "__main__":
    main()
