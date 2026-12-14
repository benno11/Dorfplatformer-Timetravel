import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
from game_server import Store, ApiError
from authenticator import totp

class AuthenticatorTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.store = Store(Path(self.temp.name) / "game.sqlite")
        self.login = {"email": "player@example.com", "password": "strong-password-123"}
        self.token = self.store.auth("register", {**self.login, "displayName": "player"}, "")["idToken"]
        self.password = {"currentPassword": self.login["password"]}
    def test_rfc_vector(self):
        self.assertEqual(totp("GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ", 1), "287082")
    def test_enrollment_login_replay_recovery_disable(self):
        with patch("game_server.time.time", return_value=1700000000):
            setup = self.store.auth("totp-start", self.password, self.token)
            secret = setup["secret"]
            self.assertTrue(setup["uri"].startswith("otpauth://totp/"))
            self.assertFalse(self.store.auth("lookup", {}, self.token)["users"][0]["totpEnabled"])
            enabled = self.store.auth("totp-confirm", {**self.password, "code": totp(secret, 1700000000//30)}, self.token)
            self.assertTrue(enabled["totpEnabled"])
            self.assertEqual(len(enabled["recoveryCodes"]), 8)
            with self.assertRaises(ApiError):
                self.store.auth("lookup", {}, self.token)
            for body in (self.login, {**self.login, "code": totp(secret, 1700000000//30)}):
                with self.assertRaises(ApiError):
                    self.store.auth("login", body, "")
            with self.assertRaises(ApiError):
                self.store.auth("login", self.login, "", issue_login_session=False)
        with patch("game_server.time.time", return_value=1700000030):
            session = self.store.auth("login", {**self.login, "code": totp(secret, 1700000030//30)}, "")
            with self.assertRaises(ApiError):
                self.store.auth("login", {**self.login, "code": totp(secret, 1700000030//30)}, "")
            recovery = enabled["recoveryCodes"][0]
            self.store.auth("login", {**self.login, "code": recovery}, "")
            with self.assertRaises(ApiError):
                self.store.auth("login", {**self.login, "code": recovery}, "")
            with self.assertRaises(ApiError):
                self.store.auth("update", {**self.password, "displayName":"other"}, session["idToken"])
            disabled = self.store.auth("totp-disable", {**self.password, "code": enabled["recoveryCodes"][1]}, session["idToken"])
            self.assertFalse(disabled["totpEnabled"])
            self.assertIn("idToken", self.store.auth("login", self.login, ""))
    def test_seed_encryption_and_expired_setup(self):
        with patch("game_server.time.time", return_value=1700000000):
            setup = self.store.auth("totp-start", self.password, self.token)
            with self.store.connect() as db:
                encrypted = db.execute("SELECT secret FROM pending_totp").fetchone()[0]
            self.assertNotEqual(encrypted, setup["secret"])
        with patch("game_server.time.time", return_value=1700000601):
            with self.assertRaises(ApiError):
                self.store.auth("totp-confirm", {**self.password,"code":totp(setup["secret"],1700000601//30)}, self.token)
    def test_rate_limit(self):
        setup = self.store.auth("totp-start", self.password, self.token)
        import time
        enabled = self.store.auth("totp-confirm", {**self.password, "code":totp(setup["secret"],int(time.time())//30)},self.token)
        for _ in range(5):
            with self.assertRaises(ApiError):
                self.store.auth("login", {**self.login,"code":"invalid"}, "")
        with self.assertRaises(ApiError) as error:
            self.store.auth("login", {**self.login,"code":enabled["recoveryCodes"][0]}, "")
        self.assertEqual(error.exception.status,429)
