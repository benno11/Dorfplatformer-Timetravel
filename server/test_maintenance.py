import http.client
import json
from pathlib import Path
import sqlite3
import tempfile
import threading
import unittest

from game_server import Store
from maintenance_server import export_snapshot, MaintenanceServer


class MaintenanceTests(unittest.TestCase):
    def test_public_snapshot_and_outage(self):
        with tempfile.TemporaryDirectory() as root:
            primary = Store(Path(root) / "primary.sqlite")
            account = primary.auth("register", {"email": "creator@example.com", "displayName": "Creator",
                "password": "strong-password-123"}, "")
            token = account["idToken"]
            published = primary.levels("PUT", "cave", False, False,
                {"name": "Crystal Cave", "data": "level data"}, token)
            snapshot = Path(root) / "public.sqlite"
            export_snapshot(primary.path, snapshot)
            with sqlite3.connect(snapshot) as db:
                tables = {r[0] for r in db.execute("SELECT name FROM sqlite_master WHERE type='table'")}
                self.assertNotIn("sessions", tables)
                self.assertNotIn("admin_events", tables)
                self.assertEqual([r[1] for r in db.execute("PRAGMA table_info(users)")], ["id", "username"])
            server = MaintenanceServer(("127.0.0.1", 0), snapshot)
            thread = threading.Thread(target=server.serve_forever, daemon=True)
            thread.start()
            def request(method, path, body=None):
                conn = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=5)
                try:
                    conn.request(method, path, body)
                    response = conn.getresponse()
                    return response.status, response.read()
                finally:
                    conn.close()
            try:
                self.assertEqual(request("GET", "/")[0], 503)
                self.assertIn(b"maintenance", request("GET", "/")[1])
                status, raw = request("GET", "/levels.json?metadata=true&page=0&q=crystal")
                self.assertEqual(status, 200)
                page = json.loads(raw)
                self.assertTrue(page["maintenance"])
                self.assertEqual(page["total"], 1)
                self.assertEqual(page["levels"]["cave"]["download_url"], published["download_url"])
                self.assertEqual(request("GET", "/levels/cave/data.json"), (200, b'"level data"'))
                self.assertEqual(request("GET", published["download_url"]), (200, b"level data"))
                self.assertEqual(request("POST", "/api/auth/login", "{}")[0], 503)
                self.assertEqual(request("PUT", "/levels/cave.json", "{}")[0], 503)
                self.assertEqual(request("DELETE", "/levels/cave.json")[0], 503)
                self.assertEqual(request("GET", "/api/profiles/Creator")[0], 503)
                self.assertEqual(primary.levels("GET", "cave", False, False, {}, "")["downloads"], 0)
                # Atomic refresh failures leave the working snapshot in place.
                with self.assertRaises(sqlite3.Error):
                    export_snapshot(Path(root) / "missing.sqlite", snapshot)
                self.assertEqual(request("GET", published["download_url"])[0], 200)
            finally:
                server.shutdown()
                server.server_close()
                thread.join()
