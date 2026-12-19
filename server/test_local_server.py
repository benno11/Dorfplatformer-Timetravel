import http.client
import json
from pathlib import Path
import tempfile
import threading
import unittest

from game_server import GameServer, local_address


class LocalServerTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.server = GameServer(("127.0.0.1", 0), Path(self.temp.name) / "local.sqlite3", local_mode=True)
        with self.server.store.connect() as db:
            db.execute("UPDATE client_version_policy SET minimum_build=0 WHERE id=1")
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join()
        self.temp.cleanup()

    def request(self, method, path, body=None, headers=None):
        conn = http.client.HTTPConnection("127.0.0.1", self.server.server_port, timeout=5)
        conn.request(method, path, json.dumps(body) if body is not None else None,
                     {"Content-Type": "application/json", "User-Agent": "DF-New/3.0.1 (build/999)", **(headers or {})})
        response = conn.getresponse()
        status, data = response.status, json.loads(response.read())
        conn.close()
        return status, data

    def test_guest_upload_play_and_no_account(self):
        self.assertTrue(self.request("GET", "/api.json")[1]["local_guest"])
        level = {"name": "LAN test", "data": "test level", "api_version_id": "999"}
        status, result = self.request("PUT", "/api/local/upload", level)
        self.assertEqual(status, 200, result)
        level_id = result["level_id"]
        url = "/levels/" + level_id
        self.assertEqual(self.request("PUT", "/api/local/upload", level)[1]["level_id"], level_id)
        self.assertEqual(self.request("GET", url + "/data.json"), (200, "test level"))
        page = self.request("GET", "/levels.json?metadata=true&page=0&page_size=10")[1]
        self.assertEqual(page["total"], 1)
        self.assertEqual(page["levels"][level_id]["owner"], "LocalGuest")
        self.assertEqual(self.request("DELETE", url + ".json")[0], 403)
        self.assertEqual(self.request("PUT", url + ".json", {**level, "data": "tampered"})[0], 403)
        self.assertEqual(self.request("PUT", url + "/vote", {"vote": "like"})[0], 403)
        self.assertEqual(self.request("POST", "/api/auth/login", {})[0], 403)
        self.assertEqual(self.request("PUT", "/api/server/update", {})[0], 403)
        self.assertEqual(self.request("PUT", "/api/local/upload", level, {"Authorization":"Bearer public-token"})[0], 403)
        self.assertEqual(self.request("GET", "/levels.json", headers={"Host": "public.example"})[0], 403)
        self.assertEqual(self.request("GET", url + "/data.json"), (200, "test level"))

    def test_private_bind_only(self):
        for address in ("127.0.0.1", "localhost", "10.1.2.3", "172.16.0.1", "192.168.0.1"):
            self.assertTrue(local_address(address))
        for address in ("0.0.0.0", "8.8.8.8", "172.32.0.1", "::1", "example.com"):
            self.assertFalse(local_address(address))
        with self.assertRaises(ValueError):
            GameServer(("0.0.0.0", 0), Path(self.temp.name) / "invalid.sqlite3", local_mode=True)

    def test_public_server_does_not_allow_guest_upload(self):
        other = GameServer(("127.0.0.1", 0), Path(self.temp.name) / "public.sqlite3")
        with other.store.connect() as db:
            db.execute("UPDATE client_version_policy SET minimum_build=0 WHERE id=1")
        thread = threading.Thread(target=other.serve_forever, daemon=True)
        thread.start()
        previous, self.server = self.server, other
        try:
            self.assertFalse(self.request("GET", "/api.json")[1]["local_guest"])
            payload = {"name": "test", "data": "test", "api_version_id": "999"}
            self.assertEqual(self.request("PUT", "/api/local/upload", payload)[0], 404)
            self.assertEqual(self.request("PUT", "/levels/attempt.json", payload)[0], 401)
        finally:
            self.server = previous
            other.shutdown()
            other.server_close()
            thread.join()


if __name__ == "__main__":
    unittest.main()
