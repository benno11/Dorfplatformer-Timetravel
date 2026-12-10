import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
import host

class HostTests(unittest.TestCase):
    def test_requires_tls_for_public(self):
        for url in ("http://example.org", "https://example.org/path", "https://user@example.org", ""):
            with self.assertRaises(SystemExit):
                host.arguments(["--data", "/tmp/data", "--public-url", url,
                                "--tls-cert", "/tmp/cert", "--tls-key", "/tmp/key"])

    def test_distinct_ports(self):
        with self.assertRaises(SystemExit):
            host.arguments(["--data", "/tmp/data", "--local-only", "--admin-port", "8080"])

    def test_local_only_preserves_standard_database_and_keys(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = Path(tmp)
            (data / "admin-key").write_text("existing-key")
            a = host.arguments(["--data", tmp, "--local-only"])
            plan, env = host.commands(a, data)
            self.assertEqual(len(plan), 1)
            cmd = plan[0][1]
            self.assertEqual(cmd[cmd.index("--database") + 1], str(data / "game.sqlite3"))
            self.assertEqual(cmd[cmd.index("--host") + 1], "127.0.0.1")
            self.assertEqual((data / "admin-key").read_text(), "existing-key")
            self.assertNotIn("ADMIN_KEY", env)

    def test_public_plan_uses_file_auth_and_private_ports(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = Path(tmp)
            auth = data / "auth"
            auth.mkdir()
            for name in ("playit.toml", "fullchain.pem", "privkey.pem"):
                (auth / name).write_text("fixture")
            a = host.arguments(["--data", tmp, "--public-url", "https://example.org",
                                "--tls-cert", str(auth / "fullchain.pem"),
                                "--tls-key", str(auth / "privkey.pem")])
            with patch.object(host, "executable", side_effect=lambda n: n):
                plan, _ = host.commands(a, data)
            self.assertEqual([x[0] for x in plan], ["game", "https", "playit"])
            self.assertIn("--secret-path", plan[2][1])
            self.assertIn(str(auth / "playit.toml"), plan[2][1])
            self.assertNotIn("fixture", plan[2][1])
            config = (data / "Caddyfile").read_text()
            self.assertIn("bind 127.0.0.1", config)
            self.assertIn("reverse_proxy 127.0.0.1:8080", config)
            self.assertNotIn("8081", config)
            self.assertEqual((auth / "playit.toml").read_text(), "fixture")

if __name__ == "__main__":
    unittest.main()
