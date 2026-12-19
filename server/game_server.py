"""Self-hosted Dorfplatformer accounts and levels. Python 3.11+, no dependencies."""
import argparse
import ipaddress
import datetime as dt
from contextlib import contextmanager
import hashlib
import hmac
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import logging
import os
from pathlib import Path
import re
import secrets
import shlex
import signal
import sqlite3
import subprocess
import sys
import threading
import time
from urllib.parse import urlsplit, parse_qs
from urllib.request import Request, urlopen
sys.path.insert(0, str(Path(__file__).resolve().parent))
import updater_config
import authenticator

ROOT = Path(__file__).resolve().parent.parent
MAX_BODY = 2 * 1024 * 1024
SESSION_SECONDS = 30 * 24 * 3600
DEFAULT_UPDATE_MANIFEST_URL = "https://benno111.github.io/Dorfplatformer-API/update-manifest.json"
USERNAME = re.compile(r"[A-Za-z0-9_-]{3,48}")
LEVEL_ID = re.compile(r"[A-Za-z0-9_-]{1,160}")
CLIENT_BUILD = re.compile(r"DF-New/[A-Za-z0-9][A-Za-z0-9 .+_-]* \(build/([1-9][0-9]{0,9})\)")


def client_build_id(user_agent):
    match = CLIENT_BUILD.fullmatch(user_agent)
    return int(match[1]) if match else None


def numeric_version_id(value):
    if isinstance(value, bool) or not isinstance(value, (str, int)):
        return None
    text = str(value)
    if not re.fullmatch(r"[0-9]{1,32}", text):
        return None
    number = int(text)
    return number if number > 0 else None



# One-time 3.0.0 rollout. Berlin is CET (UTC+1) on December 21.
MINIMUM_500_AT = dt.datetime(2026, 12, 21, 7, tzinfo=dt.timezone.utc).timestamp()
MINIMUM_500_PLAN = "stable-500-2026-12-21"
MINIMUM_500_SOURCE = "https://github.com/benno11/Dorfplatformer-Timetravel/releases/tag/draft-main-569"


def stable_500_available():
    """Do not reject old clients before the stable API is serving the update."""
    request = Request(DEFAULT_UPDATE_MANIFEST_URL, headers={
        "User-Agent": "Dorfplatformer-server-rollout",
        "Cache-Control": "no-cache",
    })
    with urlopen(request, timeout=10) as response:
        payload = response.read(1024 * 1024 + 1)
    if len(payload) > 1024 * 1024:
        return False
    manifest = json.loads(payload)
    stable = manifest.get("channels", {}).get("stable", {})
    return (manifest.get("channel") == "stable" and
            numeric_version_id(manifest.get("version_id")) == 500 and
            numeric_version_id(stable.get("version_id")) == 500 and
            stable.get("source_release_url", "").lower() == MINIMUM_500_SOURCE.lower() and
            bool(stable.get("manifest_urls")))


def apply_minimum_500(store, now=None, published=stable_500_available):
    """Apply the scheduled, persistent threshold once after the rollout time."""
    now = time.time() if now is None else now
    if now < MINIMUM_500_AT:
        return False
    with store.connect() as db:
        db.execute("""CREATE TABLE IF NOT EXISTS applied_version_rollouts(
            plan TEXT PRIMARY KEY, applied_at INTEGER NOT NULL)""")
        if db.execute("SELECT 1 FROM applied_version_rollouts WHERE plan=?", (MINIMUM_500_PLAN,)).fetchone():
            return True
        current = db.execute("SELECT minimum_build FROM client_version_policy WHERE id=1").fetchone()[0]
    # If the operator has already configured a stricter threshold, never lower it.
    if current < 500 and not published():
        return False
    with store.connect() as db:
        db.execute("BEGIN IMMEDIATE")
        if db.execute("SELECT 1 FROM applied_version_rollouts WHERE plan=?", (MINIMUM_500_PLAN,)).fetchone():
            return True
        reason = "Please update to Dorfplatformer Timetravel 3.0.0 (build 500) or newer."
        updated = db.execute("""UPDATE client_version_policy
            SET minimum_build=500,reason=?,updated_at=? WHERE id=1 AND minimum_build<500""",
            (reason, int(now)))
        if updated.rowcount:
            db.execute("INSERT INTO admin_events(action,target_id,reason,actor,created_at) VALUES(?,?,?,?,?)",
                       ("set_minimum_version", "500", reason, "scheduled-rollout", int(now)))
        db.execute("INSERT INTO applied_version_rollouts VALUES(?,?)", (MINIMUM_500_PLAN, int(now)))
    logging.info("Completed minimum-build 500 rollout; existing higher minimums were preserved.")
    return True


def minimum_500_worker(store, stop):
    """Wait for the local time, then retry publication verification if necessary."""
    while not stop.is_set():
        delay = MINIMUM_500_AT - time.time()
        if delay > 0:
            stop.wait(min(delay, 30))
            continue
        try:
            if apply_minimum_500(store):
                return
            logging.warning("Minimum-build rollout waiting for build 500 in the public stable manifest.")
        except (OSError, ValueError, TypeError, AttributeError, sqlite3.Error) as error:
            logging.warning("Minimum-build rollout not applied yet: %s", error)
        stop.wait(30)


class ApiError(Exception):
    def __init__(self, status, message, code=None, **details):
        self.status, self.message = status, message
        self.code, self.details = code, details


def password_hash(password, salt):
    return hashlib.scrypt(password.encode(), salt=bytes.fromhex(salt), n=16384, r=8, p=1).hex()


def require_password(value):
    if not isinstance(value, str) or not 10 <= len(value) <= 256:
        raise ApiError(400, "Password must contain 10 to 256 characters.")
    return value


def normalize_command(command):
    if command is None:
        return []
    if isinstance(command, (list, tuple)):
        return [str(part) for part in command if str(part)]
    command = str(command).strip()
    if not command:
        return []
    return shlex.split(command, posix=(os.name != "nt"))


def local_address(host):
    """Only numeric loopback or RFC1918 addresses are accepted in guest mode."""
    if host == "localhost":
        host = "127.0.0.1"
    try:
        address = ipaddress.IPv4Address(host)
    except (ipaddress.AddressValueError, ValueError):
        return False
    return any(address in ipaddress.IPv4Network(network) for network in
               ("127.0.0.0/8", "10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16"))


LOCAL_GUEST_ID = "local-guest"
LOCAL_GUEST_NAME = "LocalGuest"


class Store:
    record_downloads = True

    def __init__(self, path):
        self.path = str(path)
        Path(path).parent.mkdir(parents=True, exist_ok=True)
        with self.connect() as db:
            db.executescript("""
                PRAGMA journal_mode=WAL;
                CREATE TABLE IF NOT EXISTS updater_configuration(
                    id INTEGER PRIMARY KEY CHECK(id=1), config TEXT NOT NULL);
                CREATE TABLE IF NOT EXISTS users(
                    id TEXT PRIMARY KEY, email TEXT NOT NULL UNIQUE COLLATE NOCASE,
                    username TEXT NOT NULL UNIQUE COLLATE NOCASE,
                    salt TEXT NOT NULL, password TEXT NOT NULL);
                CREATE TABLE IF NOT EXISTS sessions(
                    token_hash TEXT PRIMARY KEY, user_id TEXT NOT NULL REFERENCES users(id),
                    expires INTEGER NOT NULL);
                CREATE INDEX IF NOT EXISTS sessions_user ON sessions(user_id);
                CREATE TABLE IF NOT EXISTS account_totp(
                    user_id TEXT PRIMARY KEY REFERENCES users(id) ON DELETE CASCADE,
                    secret TEXT NOT NULL, last_counter INTEGER NOT NULL);
                CREATE TABLE IF NOT EXISTS pending_totp(
                    user_id TEXT PRIMARY KEY REFERENCES users(id) ON DELETE CASCADE,
                    secret TEXT NOT NULL, expires INTEGER NOT NULL);
                CREATE TABLE IF NOT EXISTS totp_recovery(
                    user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                    digest TEXT NOT NULL, PRIMARY KEY(user_id,digest));
                CREATE TABLE IF NOT EXISTS totp_attempts(
                    user_id TEXT PRIMARY KEY REFERENCES users(id) ON DELETE CASCADE,
                    failures INTEGER NOT NULL, expires INTEGER NOT NULL);
                CREATE TABLE IF NOT EXISTS levels(
                    id TEXT PRIMARY KEY, user_id TEXT NOT NULL REFERENCES users(id),
                    name TEXT NOT NULL, data TEXT NOT NULL, api_version TEXT NOT NULL,
                    uploaded_at INTEGER NOT NULL);
                CREATE INDEX IF NOT EXISTS levels_owner ON levels(user_id);
                CREATE TABLE IF NOT EXISTS level_download_links(
                    level_id TEXT PRIMARY KEY REFERENCES levels(id) ON DELETE CASCADE,
                    link_id TEXT NOT NULL UNIQUE);
                CREATE TRIGGER IF NOT EXISTS create_level_download_link
                    AFTER INSERT ON levels
                    BEGIN
                        INSERT INTO level_download_links(level_id,link_id)
                        VALUES(NEW.id, lower(hex(randomblob(16))));
                    END;
                CREATE TABLE IF NOT EXISTS moderators(
                    user_id TEXT PRIMARY KEY REFERENCES users(id) ON DELETE CASCADE);
                CREATE TABLE IF NOT EXISTS level_difficulties(
                    level_id TEXT PRIMARY KEY REFERENCES levels(id) ON DELETE CASCADE,
                    difficulty INTEGER NOT NULL CHECK(difficulty BETWEEN 1 AND 9),
                    rated_by TEXT NOT NULL REFERENCES users(id), rated_at INTEGER NOT NULL);
                CREATE TABLE IF NOT EXISTS level_stats(
                    level_id TEXT PRIMARY KEY REFERENCES levels(id) ON DELETE CASCADE,
                    downloads INTEGER NOT NULL DEFAULT 0 CHECK(downloads >= 0));
                CREATE TABLE IF NOT EXISTS level_download_users(
                    level_id TEXT NOT NULL REFERENCES levels(id) ON DELETE CASCADE,
                    user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                    PRIMARY KEY(level_id,user_id));
                CREATE TABLE IF NOT EXISTS level_votes(
                    level_id TEXT NOT NULL REFERENCES levels(id) ON DELETE CASCADE,
                    user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                    value INTEGER NOT NULL CHECK(value IN (-1, 1)),
                    voted_at INTEGER NOT NULL,
                    PRIMARY KEY(level_id,user_id));
                CREATE INDEX IF NOT EXISTS level_votes_level ON level_votes(level_id);
                CREATE TABLE IF NOT EXISTS upload_blocks(
                    user_id TEXT PRIMARY KEY REFERENCES users(id) ON DELETE CASCADE,
                    until INTEGER, reason TEXT NOT NULL, created_at INTEGER NOT NULL);
                CREATE TABLE IF NOT EXISTS admin_events(
                    id INTEGER PRIMARY KEY AUTOINCREMENT, action TEXT NOT NULL,
                    target_id TEXT NOT NULL, reason TEXT NOT NULL, actor TEXT NOT NULL,
                    created_at INTEGER NOT NULL);
                CREATE INDEX IF NOT EXISTS admin_events_target ON admin_events(target_id,id);
                CREATE TABLE IF NOT EXISTS blocked_versions(
                    version_id TEXT PRIMARY KEY, reason TEXT NOT NULL, created_at INTEGER NOT NULL);
                CREATE TABLE IF NOT EXISTS client_version_policy(
                    id INTEGER PRIMARY KEY CHECK(id=1),
                    minimum_build INTEGER NOT NULL CHECK(minimum_build BETWEEN 0 AND 2100000000),
                    reason TEXT NOT NULL, updated_at INTEGER NOT NULL);
            """)
            # Seed this policy once for new and existing installations. Later
            # operator unblocks and custom reasons must survive server restarts.
            db.execute("BEGIN IMMEDIATE")
            # Existing databases and imported levels receive a stable public link.
            db.execute("""INSERT INTO level_download_links(level_id,link_id)
                SELECT id,lower(hex(randomblob(16))) FROM levels
                WHERE NOT EXISTS (SELECT 1 FROM level_download_links WHERE level_id=levels.id)""")
            if db.execute("PRAGMA user_version").fetchone()[0] < 6:
                reason = "Versions older than 2.3.1 are no longer supported. Update to 2.3.1 or later."
                created_at = int(time.time())
                db.executemany("INSERT OR IGNORE INTO blocked_versions VALUES(?,?,?)",
                               [(str(version), reason, created_at) for version in range(1, 27)] +
                               [("legacy", reason, created_at)])
                db.execute("PRAGMA user_version=6")
            db.execute("INSERT OR IGNORE INTO client_version_policy VALUES(1,239,?,?)",
                       ("Please update to build 239 or newer.", int(time.time())))
            if db.execute("PRAGMA user_version").fetchone()[0] < 7:
                db.execute("PRAGMA user_version=7")

    def check_client_version(self, user_agent):
        # Browsers remain usable for account management. This is compatibility
        # enforcement for official clients, not authentication or anti-cheat.
        if not user_agent.startswith("DF-New/"):
            return
        build = client_build_id(user_agent)
        version = str(build) if build is not None else "legacy"
        with self.connect() as db:
            policy = db.execute("SELECT minimum_build,reason FROM client_version_policy WHERE id=1").fetchone()
            block = db.execute("SELECT reason FROM blocked_versions WHERE version_id=?", (version,)).fetchone()
        # An explicit block takes precedence over the generic minimum build floor.
        if block:
            raise ApiError(426, "This client version is blocked. Please update the game. Reason: " + block["reason"],
                           code="client_version_blacklisted")
        if policy["minimum_build"] > 0 and (build is None or build < policy["minimum_build"]):
            raise ApiError(426, f"Minimum supported build is {policy['minimum_build']}. " + policy["reason"],
                           code="client_update_required", minimum_build=policy["minimum_build"])

    @contextmanager
    def connect(self):
        db = sqlite3.connect(self.path, timeout=10)
        db.row_factory = sqlite3.Row
        db.execute("PRAGMA foreign_keys=ON")
        try:
            with db:
                yield db
        finally:
            db.close()

    @staticmethod
    def user_data(user, db):
        restriction = db.execute("SELECT until,reason FROM upload_blocks WHERE user_id=? AND (until IS NULL OR until>?)",
                                 (user["id"], int(time.time()))).fetchone()
        warning = db.execute("SELECT reason,created_at FROM admin_events WHERE target_id=? AND action='warn' ORDER BY id DESC LIMIT 1",
                             (user["id"],)).fetchone()
        return {"localId": user["id"], "email": user["email"], "displayName": user["username"],
                 "totpEnabled": bool(db.execute("SELECT 1 FROM account_totp WHERE user_id=?", (user["id"],)).fetchone()),
                "isModerator": bool(db.execute("SELECT 1 FROM moderators WHERE user_id=?", (user["id"],)).fetchone()),
                "uploadRestriction": dict(restriction) if restriction else None,
                "warning": dict(warning) if warning else None}

    def session(self, db, user):
        token = secrets.token_urlsafe(32)
        db.execute("DELETE FROM sessions WHERE expires <= ?", (int(time.time()),))
        db.execute("INSERT INTO sessions VALUES(?,?,?)",
                   (hashlib.sha256(token.encode()).hexdigest(), user["id"], int(time.time()) + SESSION_SECONDS))
        return {**self.user_data(user, db), "idToken": token, "expiresIn": SESSION_SECONDS}

    def authenticate(self, db, token):
        if not isinstance(token, str) or not 20 <= len(token) <= 256:
            raise ApiError(401, "Sign in to continue.")
        user = db.execute("""SELECT users.* FROM users JOIN sessions ON users.id=sessions.user_id
            WHERE token_hash=? AND expires>?""",
            (hashlib.sha256(token.encode()).hexdigest(), int(time.time()))).fetchone()
        if not user:
            raise ApiError(401, "Session expired or revoked. Please sign in again.")
        return user

    @staticmethod
    def require_current_password(user, body):
        current = body.get("currentPassword", "")
        if not isinstance(current, str) or len(current) > 256 or not hmac.compare_digest(
                password_hash(current, user["salt"]), user["password"]):
            raise ApiError(401, "Current password is required.")

    @staticmethod
    def check_totp_rate(db, user_id, now):
        attempt = db.execute("SELECT failures,expires FROM totp_attempts WHERE user_id=?", (user_id,)).fetchone()
        if attempt and attempt["expires"] > now and attempt["failures"] >= 5:
            raise ApiError(429, "Too many authenticator attempts. Try again in five minutes.")

    @staticmethod
    def reject_totp(db, user_id, now):
        db.execute("""INSERT INTO totp_attempts VALUES(?,1,?)
            ON CONFLICT(user_id) DO UPDATE SET
            failures=CASE WHEN expires<=? THEN 1 ELSE failures+1 END,
            expires=CASE WHEN expires<=? THEN excluded.expires ELSE expires END""",
            (user_id, now+300, now, now))
        db.commit()
        raise ApiError(401, "Invalid or already used authenticator or recovery code.")

    def totp_cipher(self, db, create=False):
        if create:
            create = not db.execute("SELECT 1 FROM account_totp LIMIT 1").fetchone() and not db.execute(
                "SELECT 1 FROM pending_totp WHERE expires>? LIMIT 1", (int(time.time()),)).fetchone()
        try:
            return authenticator.seed_cipher(self.path, create)
        except Exception:
            raise ApiError(503, "Authenticator key storage unavailable. Contact the server operator.") from None

    def totp_secret(self, db, encrypted):
        try:
            return self.totp_cipher(db).decrypt(encrypted.encode("ascii")).decode("ascii")
        except Exception:
            raise ApiError(503, "Authenticator key storage unavailable. Contact the server operator.") from None

    def require_totp(self, db, user, code):
        user_id = user["id"]
        factor = db.execute("SELECT * FROM account_totp WHERE user_id=?", (user_id,)).fetchone()
        if not factor:
            return
        now = int(time.time())
        self.check_totp_rate(db, user_id, now)
        if code is None or code == "":
            raise ApiError(401, "Authenticator code required.")
        counter = authenticator.matching_counter(self.totp_secret(db, factor["secret"]), code, now, factor["last_counter"])
        if counter is not None:
            db.execute("UPDATE account_totp SET last_counter=? WHERE user_id=?", (counter, user_id))
        else:
            digest = authenticator.recovery_digest(code)
            if digest is None or not db.execute("DELETE FROM totp_recovery WHERE user_id=? AND digest=?",
                                                  (user_id, digest)).rowcount:
                self.reject_totp(db, user_id, now)
        db.execute("DELETE FROM totp_attempts WHERE user_id=?", (user_id,))

    def auth(self, action, body, token, *, issue_login_session=True):
        with self.connect() as db:
            # Serialize verification, code consumption and session issuance.
            if action != "lookup":
                db.execute("BEGIN IMMEDIATE")
            if action in ("register", "login"):
                email = body.get("email")
                if not isinstance(email, str) or len(email) > 254 or not re.fullmatch(r"[^\s@]+@[^\s@]+\.[^\s@]+", email):
                    raise ApiError(400, "A valid email address is required.")
                email = email.strip().lower()
                password = require_password(body.get("password"))
                if action == "register":
                    username = body.get("displayName", "")
                    if not isinstance(username, str) or not USERNAME.fullmatch(username):
                        raise ApiError(400, "Username must be 3 to 48 letters, numbers, underscores or hyphens.")
                    salt = secrets.token_hex(16)
                    digest = password_hash(password, salt)
                    try:
                        db.execute("INSERT INTO users VALUES(?,?,?,?,?)",
                                   (secrets.token_hex(16), email, username, salt, digest))
                    except sqlite3.IntegrityError:
                        raise ApiError(409, "Email or username is already registered.") from None
                user = db.execute("SELECT * FROM users WHERE email=?", (email,)).fetchone()
                # Do the same expensive operation for unknown accounts.
                digest = password_hash(password, user["salt"] if user else "00" * 16)
                if not user or not hmac.compare_digest(digest, user["password"]):
                    raise ApiError(401, "Invalid email or password.")
                if action == "login":
                    self.require_totp(db, user, body.get("code"))
                if action == "login" and not issue_login_session:
                    return self.user_data(user, db)
                return self.session(db, user)

            user = self.authenticate(db, token or body.get("idToken", ""))
            if action == "lookup":
                return {"users": [self.user_data(user, db)]}
            if action == "logout":
                db.execute("DELETE FROM sessions WHERE token_hash=?",
                           (hashlib.sha256((token or body.get("idToken", "")).encode()).hexdigest(),))
                return {"ok": True}
            if action in ("totp-start", "totp-confirm", "totp-disable"):
                self.require_current_password(user, body)
                user_id = user["id"]
                now = int(time.time())
                enabled = db.execute("SELECT 1 FROM account_totp WHERE user_id=?", (user_id,)).fetchone()
                if action == "totp-start":
                    if enabled:
                        raise ApiError(409, "Authenticator is already enabled.")
                    secret = authenticator.new_secret()
                    encrypted = self.totp_cipher(db, create=True).encrypt(secret.encode("ascii")).decode("ascii")
                    db.execute("INSERT OR REPLACE INTO pending_totp VALUES(?,?,?)", (user_id, encrypted, now+600))
                    return {"secret": secret, "uri": authenticator.provisioning_uri(secret, user["email"]), "expiresIn": 600}
                if action == "totp-confirm":
                    if enabled:
                        raise ApiError(409, "Authenticator is already enabled.")
                    pending = db.execute("SELECT secret FROM pending_totp WHERE user_id=? AND expires>?", (user_id, now)).fetchone()
                    if not pending:
                        raise ApiError(400, "Authenticator setup expired. Start again.")
                    self.check_totp_rate(db, user_id, now)
                    counter = authenticator.matching_counter(self.totp_secret(db, pending["secret"]), body.get("code"), now)
                    if counter is None:
                        self.reject_totp(db, user_id, now)
                    db.execute("INSERT INTO account_totp VALUES(?,?,?)", (user_id, pending["secret"], counter))
                    codes = [authenticator.recovery_code() for _ in range(8)]
                    db.execute("DELETE FROM totp_recovery WHERE user_id=?", (user_id,))
                    db.executemany("INSERT INTO totp_recovery VALUES(?,?)",
                                   [(user_id, authenticator.recovery_digest(code)) for code in codes])
                else:
                    if not enabled:
                        raise ApiError(409, "Authenticator is not enabled.")
                    self.require_totp(db, user, body.get("code"))
                    db.execute("DELETE FROM account_totp WHERE user_id=?", (user_id,))
                    db.execute("DELETE FROM totp_recovery WHERE user_id=?", (user_id,))
                db.execute("DELETE FROM pending_totp WHERE user_id=?", (user_id,))
                db.execute("DELETE FROM totp_attempts WHERE user_id=?", (user_id,))
                db.execute("DELETE FROM sessions WHERE user_id=?", (user_id,))
                result = self.session(db, user)
                if action == "totp-confirm":
                    result["recoveryCodes"] = codes
                return result
            if action == "update":
                self.require_current_password(user, body)
                self.require_totp(db, user, body.get("code"))
                if "displayName" in body:
                    username = body["displayName"]
                    if not isinstance(username, str) or not USERNAME.fullmatch(username):
                        raise ApiError(400, "Invalid username.")
                    try:
                        db.execute("UPDATE users SET username=? WHERE id=?", (username, user["id"]))
                    except sqlite3.IntegrityError:
                        raise ApiError(409, "Username is already registered.") from None
                if "password" in body:
                    password = require_password(body["password"])
                    salt = secrets.token_hex(16)
                    db.execute("UPDATE users SET salt=?,password=? WHERE id=?",
                               (salt, password_hash(password, salt), user["id"]))
                db.execute("DELETE FROM sessions WHERE user_id=?", (user["id"],))
                return self.session(db, db.execute("SELECT * FROM users WHERE id=?", (user["id"],)).fetchone())
            raise ApiError(404, "Unknown account action.")

    def set_moderator(self, username, enabled):
        """Operator-only role management; deliberately not exposed over HTTP."""
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            user = db.execute("SELECT id FROM users WHERE username=?", (username,)).fetchone()
            if not user:
                raise ValueError("Account does not exist.")
            if enabled:
                db.execute("INSERT OR IGNORE INTO moderators VALUES(?)", (user["id"],))
            else:
                db.execute("DELETE FROM moderators WHERE user_id=?", (user["id"],))
            db.execute("INSERT INTO admin_events(action,target_id,reason,actor,created_at) VALUES(?,?,?,?,?)",
                       ("grant_moderator" if enabled else "revoke_moderator", user["id"],
                        "Role updated from server console.", "console", int(time.time())))

    def require_moderator(self, token):
        with self.connect() as db:
            user = self.authenticate(db, token)
            if not db.execute("SELECT 1 FROM moderators WHERE user_id=?", (user["id"],)).fetchone():
                raise ApiError(403, "Only moderators can trigger server updates.")
            return dict(user)

    def audit_event(self, action, target, reason, actor):
        with self.connect() as db:
            db.execute("INSERT INTO admin_events(action,target_id,reason,actor,created_at) VALUES(?,?,?,?,?)",
                       (action, target, reason, actor, int(time.time())))

    def rate_difficulty(self, level_id, body, token):
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            user = self.authenticate(db, token)
            if not db.execute("SELECT 1 FROM moderators WHERE user_id=?", (user["id"],)).fetchone():
                raise ApiError(403, "Only moderators can set difficulty.")
            difficulty = body.get("difficulty")
            if type(difficulty) is not int or not 0 <= difficulty <= 9:
                raise ApiError(400, "Difficulty must be an integer from 0 (Unrated) to 9.")
            if not db.execute("SELECT 1 FROM levels WHERE id=?", (level_id,)).fetchone():
                raise ApiError(404, "Level not found.")
            if difficulty == 0:
                db.execute("DELETE FROM level_difficulties WHERE level_id=?", (level_id,))
                db.execute("INSERT INTO admin_events(action,target_id,reason,actor,created_at) VALUES(?,?,?,?,?)",
                           ("unrate_level", level_id, "Difficulty cleared", user["id"], int(time.time())))
                return {"level_id": level_id, "difficulty": None}
            db.execute("""INSERT INTO level_difficulties VALUES(?,?,?,?)
                ON CONFLICT(level_id) DO UPDATE SET difficulty=excluded.difficulty,
                rated_by=excluded.rated_by,rated_at=excluded.rated_at""",
                (level_id, difficulty, user["id"], int(time.time())))
            db.execute("INSERT INTO admin_events(action,target_id,reason,actor,created_at) VALUES(?,?,?,?,?)",
                       ("rate_level", level_id, "Difficulty set to " + str(difficulty), user["id"], int(time.time())))
            return {"level_id": level_id, "difficulty": difficulty}

    def vote_level(self, level_id, body, token):
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            user = self.authenticate(db, token)
            if not db.execute("SELECT 1 FROM levels WHERE id=?", (level_id,)).fetchone():
                raise ApiError(404, "Level not found.")
            value = body.get("vote")
            if value in ("like", "up", 1):
                value = 1
            elif value in ("dislike", "down", -1):
                value = -1
            elif value in ("clear", None, 0):
                db.execute("DELETE FROM level_votes WHERE level_id=? AND user_id=?", (level_id, user["id"]))
                return self.level_reactions(db, level_id)
            else:
                raise ApiError(400, "Vote must be like, dislike or clear.")
            db.execute("""INSERT INTO level_votes(level_id,user_id,value,voted_at) VALUES(?,?,?,?)
                ON CONFLICT(level_id,user_id) DO UPDATE SET value=excluded.value,voted_at=excluded.voted_at""",
                (level_id, user["id"], value, int(time.time())))
            return self.level_reactions(db, level_id)

    @staticmethod
    def level_reactions(db, level_id):
        stats = db.execute("""SELECT
                COALESCE(SUM(CASE WHEN value=1 THEN 1 ELSE 0 END),0) AS likes,
                COALESCE(SUM(CASE WHEN value=-1 THEN 1 ELSE 0 END),0) AS dislikes
            FROM level_votes WHERE level_id=?""", (level_id,)).fetchone()
        downloads = db.execute("SELECT downloads FROM level_stats WHERE level_id=?", (level_id,)).fetchone()
        return {"level_id": level_id,
                "downloads": downloads["downloads"] if downloads else 0,
                "likes": stats["likes"],
                "dislikes": stats["dislikes"]}

    @staticmethod
    def level_select_sql(fields):
        return f"""SELECT {fields},users.username,d.difficulty,links.link_id,
                COALESCE(s.downloads,0) AS downloads,
                COALESCE(v.likes,0) AS likes,
                COALESCE(v.dislikes,0) AS dislikes
            FROM levels
            JOIN users ON users.id=levels.user_id
            JOIN level_download_links links ON links.level_id=levels.id
            LEFT JOIN level_difficulties d ON d.level_id=levels.id
            LEFT JOIN level_stats s ON s.level_id=levels.id
            LEFT JOIN (
                SELECT level_id,
                    SUM(CASE WHEN value=1 THEN 1 ELSE 0 END) AS likes,
                    SUM(CASE WHEN value=-1 THEN 1 ELSE 0 END) AS dislikes
                FROM level_votes GROUP BY level_id
            ) v ON v.level_id=levels.id"""

    def record_unique_download(self, db, level_id, token):
        if not self.record_downloads or not token:
            return
        try:
            user = self.authenticate(db, token)
        except ApiError as error:
            if error.status == 401:
                return
            raise
        inserted = db.execute("INSERT OR IGNORE INTO level_download_users(level_id,user_id) VALUES(?,?)",
                              (level_id, user["id"])).rowcount
        if inserted:
            db.execute("""INSERT INTO level_stats(level_id,downloads) VALUES(?,1)
                ON CONFLICT(level_id) DO UPDATE SET downloads=downloads+1""", (level_id,))

    def download_published_level(self, link_id, client_version=None, token=""):
        with self.connect() as db:
            # Resolve and count under one transaction; deleted IDs cannot be reused
            # to make an old link download another creator's content.
            if self.record_downloads:
                db.execute("BEGIN IMMEDIATE")
            row = db.execute("""SELECT levels.id,levels.data,levels.api_version
                FROM level_download_links links JOIN levels ON levels.id=links.level_id
                WHERE links.link_id=?""", (link_id,)).fetchone()
            if not row:
                raise ApiError(404, "Download link not found.")
            version = numeric_version_id(row["api_version"])
            if client_version is not None and (version is None or version > client_version):
                raise ApiError(426, "This level requires a newer game version.")
            self.record_unique_download(db, row["id"], token)
            return row["data"], row["id"]

    def public_profile(self, username, *, include_unpublished=False):
        # Private zero-level accounts are visible to their authenticated owner only.
        if not USERNAME.fullmatch(username):
            raise ApiError(400, "Invalid creator username.")
        with self.connect() as db:
            row = db.execute("""SELECT users.username, COUNT(levels.id) AS level_count,
                COALESCE(SUM(stats.downloads),0) AS downloads,
                COALESCE(SUM(votes.likes),0) AS likes,
                COALESCE(SUM(votes.dislikes),0) AS dislikes
                FROM users LEFT JOIN levels ON levels.user_id=users.id
                LEFT JOIN level_stats stats ON stats.level_id=levels.id
                LEFT JOIN (
                    SELECT level_id, SUM(value=1) AS likes, SUM(value=-1) AS dislikes
                    FROM level_votes GROUP BY level_id
                ) votes ON votes.level_id=levels.id
                WHERE users.username=? COLLATE NOCASE GROUP BY users.id
                HAVING COUNT(levels.id)>0 OR ?""", (username, int(include_unpublished))).fetchone()
            if not row:
                raise ApiError(404, "Creator profile not found.")
            return dict(row)

    def own_profile(self, token):
        with self.connect() as db:
            user = self.authenticate(db, token)
            username = user["username"]
        return self.public_profile(username, include_unpublished=True)

    def prepare_local_guest(self):
        # Internal owner only: no usable password or token is issued.
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            if not db.execute("SELECT 1 FROM users WHERE id=?", (LOCAL_GUEST_ID,)).fetchone():
                db.execute("INSERT INTO users VALUES(?,?,?,?,?)",
                           (LOCAL_GUEST_ID, "local-guest@invalid.local", LOCAL_GUEST_NAME,
                            secrets.token_hex(16), secrets.token_hex(32)))

    def upload_local_guest(self, body, client_version):
        name, data = body.get("name"), body.get("data")
        if not isinstance(name, str) or not 1 <= len(name.strip()) <= 160:
            raise ApiError(400, "Level name must contain 1 to 160 characters.")
        if not isinstance(data, str) or not data.strip() or len(data.encode()) > MAX_BODY - 4096:
            raise ApiError(400, "Level data must be nonempty text smaller than 2 MiB.")
        # Append-only, content-addressed uploads make retries idempotent and
        # prevent another unauthenticated device from replacing published data.
        digest = hashlib.sha256(json.dumps([name.strip(), data], ensure_ascii=False).encode()).hexdigest()
        return self.levels("PUT", "LocalGuest-" + digest, False, False, body, "",
                           client_version=client_version, local_guest=True)

    def levels(self, method, level_id, data_only, shallow, body, token, metadata=False, client_version=None,
               page=None, page_size=10, difficulty_filter="all", search="", author="", local_guest=False):
        if not isinstance(search, str) or len(search) > 160 or not isinstance(author, str) or (author and not USERNAME.fullmatch(author)):
            raise ApiError(400, "Invalid level search or creator.")
        search = search.strip()
        if search or author:
            if method != "GET" or level_id:
                raise ApiError(400, "Search is only supported for level lists.")
            if page is None:
                page = 0
        def compatible(version):
            uploaded_version = numeric_version_id(version)
            return client_version is None or (uploaded_version is not None and uploaded_version <= client_version)

        with self.connect() as db:
            if method == "GET":
                if not level_id:
                    if page is not None:
                        if type(page) is not int or not 0 <= page <= 2147483647:
                            raise ApiError(400, "Page must be a nonnegative integer.")
                        if type(page_size) is not int or not 1 <= page_size <= 100:
                            raise ApiError(400, "Page size must be between 1 and 100.")
                        filters = {"all": "1", "easy": "d.difficulty BETWEEN 1 AND 3",
                                   "medium": "d.difficulty BETWEEN 4 AND 6",
                                   "hard": "d.difficulty BETWEEN 7 AND 9", "unrated": "d.difficulty IS NULL"}
                        if difficulty_filter not in filters:
                            raise ApiError(400, "Unknown difficulty filter.")
                        db.create_function("version_compatible", 1, compatible, deterministic=True)
                        where = " WHERE version_compatible(levels.api_version) AND " + filters[difficulty_filter]
                        params = []
                        if search:
                            # instr treats % and _ literally; never interpolate user text into SQL.
                            where += " AND (instr(lower(levels.name),lower(?))>0 OR instr(lower(levels.id),lower(?))>0 OR instr(lower(users.username),lower(?))>0)"
                            params.extend([search] * 3)
                        if author:
                            where += " AND users.username=? COLLATE NOCASE"
                            params.append(author)
                        total = db.execute("SELECT COUNT(*) FROM levels JOIN users ON users.id=levels.user_id "
                                           "LEFT JOIN level_difficulties d ON d.level_id=levels.id" + where, params).fetchone()[0]
                        page_count = max(1, (total + page_size - 1) // page_size)
                        page = min(page, page_count - 1)
                        fields = "levels.id,levels.name,levels.api_version,levels.uploaded_at" if metadata or shallow else "levels.*"
                        rows = db.execute(self.level_select_sql(fields) + where + " ORDER BY levels.id LIMIT ? OFFSET ?",
                                          (*params, page_size, page * page_size)).fetchall()
                        levels = {r["id"]: True if shallow else self.level_data(r, include_data=not metadata) for r in rows}
                        return {"levels": levels, "page": page, "page_size": page_size,
                                "total": total, "page_count": page_count}
                    if shallow:
                        return {row["id"]: True for row in db.execute("SELECT id,api_version FROM levels ORDER BY id")
                                if compatible(row["api_version"])}
                    fields = "levels.id,levels.name,levels.api_version,levels.uploaded_at" if metadata else "levels.*"
                    rows = db.execute(self.level_select_sql(fields) + " ORDER BY levels.id").fetchall()
                    return {r["id"]: self.level_data(r, include_data=not metadata) for r in rows
                            if compatible(r["api_version"])}
                if data_only and self.record_downloads and token:
                    db.execute("BEGIN IMMEDIATE")
                row = db.execute(self.level_select_sql("levels.*") + " WHERE levels.id=?", (level_id,)).fetchone()
                if not row:
                    raise ApiError(404, "Level not found.")
                if not compatible(row["api_version"]):
                    raise ApiError(426, "This level requires a newer or unrecognized game version. Please update the game.")
                if data_only:
                    self.record_unique_download(db, level_id, token)
                    return row["data"]
                return self.level_data(row)
            if not level_id or data_only:
                raise ApiError(405, "Write a complete level object.")
            # Only the dedicated local upload route enables this guest path.
            if local_guest and method != "PUT":
                raise ApiError(403, "Guest uploads are append-only.")
            user = db.execute("SELECT * FROM users WHERE id=?", (LOCAL_GUEST_ID,)).fetchone() if local_guest else self.authenticate(db, token)
            if not user:
                raise ApiError(403, "Guest uploads are disabled.")
            # Serialize ownership checks with writes so concurrent uploads cannot claim another user's ID.
            db.execute("BEGIN IMMEDIATE")
            existing = db.execute("SELECT user_id,data FROM levels WHERE id=?", (level_id,)).fetchone()
            if existing and existing["user_id"] != user["id"]:
                raise ApiError(403, "This level belongs to another account.")
            if method == "DELETE":
                if not existing:
                    raise ApiError(404, "Level not found.")
                db.execute("DELETE FROM levels WHERE id=?", (level_id,))
                return {"ok": True}
            if method != "PUT":
                raise ApiError(405, "Method not allowed.")
            restriction = db.execute("SELECT reason FROM upload_blocks WHERE user_id=? AND (until IS NULL OR until>?)",
                                     (user["id"], int(time.time()))).fetchone()
            if restriction:
                raise ApiError(403, "Uploads suspended: " + restriction["reason"])
            protected = {"difficulty", "downloads", "likes", "dislikes", "download_url", "link_id"}
            spoofed = protected.intersection(body)
            if spoofed:
                raise ApiError(403, "Level stats and ratings are server-owned fields.")
            name, data = body.get("name"), body.get("data")
            if not isinstance(name, str) or not 1 <= len(name.strip()) <= 160:
                raise ApiError(400, "Level name must contain 1 to 160 characters.")
            if not isinstance(data, str) or not data.strip() or len(data.encode()) > MAX_BODY - 4096:
                raise ApiError(400, "Level data must be nonempty text smaller than 2 MiB.")
            # Official clients identify the actual uploading build in their
            # User-Agent; editable asset/payload values cannot lower that ID.
            version = client_version if client_version is not None else body.get(
                "api_version_id", body.get("level_api_version_id", "1"))
            version = numeric_version_id(version)
            if version is None:
                raise ApiError(400, "API version ID must be a positive integer of at most 32 digits.")
            if local_guest and existing:
                link = db.execute("SELECT link_id FROM level_download_links WHERE level_id=?", (level_id,)).fetchone()
                return {"level_id": level_id, "owner": user["username"], "ok": True,
                        "download_url": "/downloads/" + link["link_id"]}
            if not existing and db.execute("SELECT count(*) FROM levels WHERE user_id=?", (user["id"],)).fetchone()[0] >= 100:
                raise ApiError(409, "Account level limit reached (100).")
            db.execute("""INSERT INTO levels VALUES(?,?,?,?,?,?)
                ON CONFLICT(id) DO UPDATE SET name=excluded.name,data=excluded.data,
                api_version=excluded.api_version,uploaded_at=excluded.uploaded_at""",
                (level_id, user["id"], name.strip(), data, str(version), int(time.time())))
            if existing and existing["data"] != data:
                db.execute("DELETE FROM level_difficulties WHERE level_id=?", (level_id,))
            link = db.execute("SELECT link_id FROM level_download_links WHERE level_id=?", (level_id,)).fetchone()
            return {"level_id": level_id, "owner": user["username"], "ok": True,
                    "download_url": "/downloads/" + link["link_id"]}

    @staticmethod
    def level_data(row, include_data=True):
        result = {"level_id": row["id"], "owner": row["username"], "name": row["name"],
                  "difficulty": row["difficulty"], "api_version_id": row["api_version"],
                  "uploaded_at": row["uploaded_at"], "downloads": row["downloads"],
                  "likes": row["likes"], "dislikes": row["dislikes"],
                  "download_url": "/downloads/" + row["link_id"]}
        if include_data:
            result["data"] = row["data"]
        return result


class GameServer(ThreadingHTTPServer):
    daemon_threads = True
    def __init__(self, address, database, public_url="", releases=None,
                 update_manifest_url=DEFAULT_UPDATE_MANIFEST_URL, server_update_command=None,
                 server_update_cwd=None, handler=None, server_update_timeout=900, maze_tokens=None,
                 local_mode=False):
        self.local_mode = bool(local_mode)
        if self.local_mode:
            if not local_address(address[0]) or public_url or server_update_command or maze_tokens:
                raise ValueError("Local guest mode requires a private IPv4 bind and no public URL, server update command or maze authentication.")
            if address[0] == "localhost":
                address = ("127.0.0.1", address[1])
        self.releases = Path(releases or ROOT / "server/releases").resolve()
        self.store = Store(database)
        if self.local_mode:
            self.store.prepare_local_guest()
        self.maze_tokens = maze_tokens
        self.public_url = public_url.rstrip("/")
        self.update_manifest_url = (update_manifest_url or "").strip()
        self.server_update_command = normalize_command(server_update_command)
        self.server_update_cwd = str(server_update_cwd or ROOT)
        if type(server_update_timeout) is not int or not 1 <= server_update_timeout <= 86400:
            raise ValueError("Server update timeout must be from 1 to 86400 seconds.")
        self.server_update_timeout = server_update_timeout
        self.server_update_lock = threading.Lock()
        self.server_update_status = {
            "configured": bool(self.server_update_command),
            "running": False,
            "state": "idle" if self.server_update_command else "not_configured",
            "detail": "Ready." if self.server_update_command else "SERVER_UPDATE_COMMAND is not configured.",
            "started_at": None,
            "finished_at": None,
            "exit_code": None,
            "triggered_by": None,
        }
        self.slots = threading.BoundedSemaphore(32)
        self.rate_lock = threading.Lock()
        self.attempts = {}
        super().__init__(address, handler or Handler)

    def get_updater_config(self):
        return updater_config.read_config(self.store, {
            "enabled": bool(self.server_update_command), "command": self.server_update_command,
            "cwd": self.server_update_cwd, "timeout_seconds": self.server_update_timeout,
            "manifest_url": self.update_manifest_url})

    def get_server_update_status(self):
        config = self.get_updater_config()
        with self.server_update_lock:
            status = dict(self.server_update_status)
        status["configured"] = bool(config["enabled"] and config["command"])
        if not status["running"] and status["state"] in ("idle", "not_configured"):
            status["state"] = "idle" if status["configured"] else "not_configured"
            status["detail"] = "Ready." if status["configured"] else "Server updater is disabled or not configured."
        return status

    def trigger_server_update(self, user):
        config = self.get_updater_config()
        if not config["enabled"] or not config["command"]:
            raise ApiError(503, "Server update command is not configured.")
        with self.server_update_lock:
            if self.server_update_status["running"]:
                return dict(self.server_update_status)
            self.server_update_status.update({
                "configured": True,
                "running": True,
                "state": "running",
                "detail": "Server update started.",
                "started_at": int(time.time()),
                "finished_at": None,
                "exit_code": None,
                "triggered_by": user["username"],
            })
            status = dict(self.server_update_status)
        self.store.audit_event("server_update_requested", "server", "Triggered from in-game moderator action.", user["id"])
        thread = threading.Thread(target=self._run_server_update, args=(user, config), daemon=True)
        thread.start()
        return status

    def _run_server_update(self, user, config):
        exit_code = -1
        detail = "Server update failed."
        state = "failed"
        try:
            process = subprocess.Popen(config["command"], cwd=config["cwd"],
                                       stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                       stderr=subprocess.DEVNULL,
                                       **({"creationflags": subprocess.CREATE_NO_WINDOW} if os.name == "nt"
                                          else {"start_new_session": True}))
            try:
                exit_code = process.wait(timeout=config["timeout_seconds"])
            except subprocess.TimeoutExpired:
                # Update scripts may spawn git/build/restart helpers. Stop their
                # process tree as well, so a timed-out run cannot keep updating.
                if os.name == "nt":
                    try:
                        subprocess.run(["taskkill", "/PID", str(process.pid), "/T", "/F"],
                                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                       creationflags=subprocess.CREATE_NO_WINDOW, timeout=10)
                    except (OSError, subprocess.TimeoutExpired):
                        logging.exception("Could not stop updater process tree; stopping its main process")
                else:
                    try:
                        os.killpg(process.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                if process.poll() is None:
                    process.kill()
                exit_code = process.wait()
                detail = "Server update exceeded its " + str(config["timeout_seconds"]) + " second timeout."
                raise TimeoutError(detail)
            if exit_code == 0:
                state = "succeeded"
                detail = "Server update command completed."
            else:
                detail = "Server update command exited with code " + str(exit_code) + "."
        except TimeoutError:
            pass
        except Exception as error:
            detail = "Server update command failed to start: " + str(error)
        try:
            self.store.audit_event("server_update_" + state, "server", detail, user["id"])
        except Exception:
            logging.exception("Could not record server update audit event")
        with self.server_update_lock:
            self.server_update_status.update({
                "running": False,
                "state": state,
                "detail": detail,
                "finished_at": int(time.time()),
                "exit_code": exit_code,
            })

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

    def throttle(self, ip):
        now = time.monotonic()
        with self.rate_lock:
            self.attempts = {key: value for key, value in self.attempts.items() if value[1] > now}
            count, expiry = self.attempts.get(ip, (0, now + 60))
            if count >= 20 or (ip not in self.attempts and len(self.attempts) >= 10000):
                raise ApiError(429, "Too many account requests. Try again in a minute.")
            self.attempts[ip] = (count + 1, expiry)


class Handler(BaseHTTPRequestHandler):
    server_version = "DorfServer/1"
    def setup(self):
        super().setup()
        self.connection.settimeout(15)

    def log_message(self, fmt, *args):
        # Never log request URLs, credentials or session tokens.
        logging.info("request from %s", self.client_address[0])

    def send(self, status, value, content_type="application/json; charset=utf-8", *, csp=None, attachment=None):
        payload = json.dumps(value, ensure_ascii=False).encode() if content_type.startswith("application/json") else value
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(payload)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Referrer-Policy", "no-referrer")
        self.send_header("X-Frame-Options", "DENY")
        if attachment:
            self.send_header("Content-Disposition", 'attachment; filename="' + attachment + '"')
        if csp:
            self.send_header("Content-Security-Policy", csp)
        self.end_headers()
        self.wfile.write(payload)

    def redirect(self, location):
        if not location.startswith(("http://", "https://")) or any(ord(ch) < 32 for ch in location):
            raise ApiError(500, "Update manifest redirect is misconfigured.")
        self.send_response(302)
        self.send_header("Location", location)
        self.send_header("Content-Length", "0")
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Referrer-Policy", "no-referrer")
        self.end_headers()

    def body(self, limit=MAX_BODY):
        if self.headers.get("Transfer-Encoding"):
            raise ApiError(400, "Chunked request bodies are not supported.")
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            raise ApiError(400, "Invalid Content-Length.") from None
        if length < 0 or length > limit:
            raise ApiError(413, "Request body exceeds the size limit." if limit != MAX_BODY else "Request body exceeds 2 MiB.")
        if self.headers.get_content_type() != "application/json":
            raise ApiError(415, "Use application/json.")
        try:
            raw = self.rfile.read(length)
            if len(raw) != length:
                raise ValueError()
            data = json.loads(raw, parse_constant=lambda _: (_ for _ in ()).throw(ValueError()))
        except (ValueError, UnicodeDecodeError, RecursionError):
            raise ApiError(400, "Invalid JSON body.") from None
        if not isinstance(data, dict):
            raise ApiError(400, "JSON body must be an object.")
        return data

    def handle_maze_auth(self, path, token):
        if not self.server.maze_tokens:
            raise ApiError(404, "Project 3D maze sign-in is disabled.")
        from maze_auth import CHALLENGE, PORTAL_BODY_LIMIT, REDEMPTION_BODY, REDEMPTION_HEX_LENGTH, TOKEN_BYTES

        if self.command == "GET" and path in ("/maze-connect", "/maze-connect.js"):
            page = path == "/maze-connect"
            asset = Path(__file__).resolve().parent / "web" / ("maze-connect.html" if page else "maze-connect.js")
            self.send(200, asset.read_bytes(), "text/html; charset=utf-8" if page else "text/javascript; charset=utf-8",
                      csp="default-src 'none'; script-src 'self'; connect-src 'self'; form-action 'self'; frame-ancestors 'none'")
            return
        if self.command == "POST" and path == "/maze-connect":
            self.server.throttle(self.client_address[0])
            body = self.body(PORTAL_BODY_LIMIT)
            challenge = body.get("challenge")
            if not isinstance(challenge, str) or not CHALLENGE.fullmatch(challenge):
                raise ApiError(400, "Open sign-in from a valid Project 3D maze connection.")
            if token:
                user = self.server.store.auth("lookup", {}, token)["users"][0]
            else:
                user = self.server.store.auth("login", body, "", issue_login_session=False)
            name = user["displayName"]
            proof = self.server.maze_tokens.issue(name, challenge)
            self.send(200, {"username": name, "proof": proof})
            return
        if self.command == "POST" and path == "/maze-redeem":
            if (self.headers.get("Transfer-Encoding") or
                    self.headers.get("Content-Length") != str(REDEMPTION_HEX_LENGTH) or
                    self.headers.get_content_type() != "text/plain"):
                raise ApiError(400, "Invalid maze token request.")
            body = self.rfile.read(REDEMPTION_HEX_LENGTH).decode("ascii", errors="replace")
            if not REDEMPTION_BODY.fullmatch(body):
                raise ApiError(400, "Invalid maze token request.")
            data = bytes.fromhex(body)
            receipt = self.server.maze_tokens.redeem(data[:TOKEN_BYTES], data[TOKEN_BYTES:])
            if receipt is None:
                raise ApiError(401, "Invalid, expired or already used maze token.")
            self.send(200, receipt, "text/plain; charset=ascii")
            return
        raise ApiError(405, "Method not allowed.")

    def handle_api(self):
        try:
            url = urlsplit(self.path)
            path = url.path
            if self.server.local_mode:
                # A local server is for trusted LAN use, not a tunnel or public
                # reverse proxy. Also reject public browser Host names.
                host = self.headers.get("Host", "")
                try:
                    authority = urlsplit("//" + host)
                    permitted = (not authority.username and not authority.password and
                                 not authority.path and not authority.query and not authority.fragment and
                                 local_address(authority.hostname or ""))
                except ValueError:
                    permitted = False
                if not local_address(self.client_address[0]) or not permitted:
                    raise ApiError(403, "Local guest mode is restricted to private network addresses.")
                if path == "/api/local/upload":
                    if self.command != "PUT":
                        raise ApiError(405, "Use PUT to upload a guest level.")
                    if self.headers.get("Authorization", "").strip() not in ("", "Bearer"):
                        raise ApiError(403, "Do not send account credentials to local guest mode.")
                    agent = self.headers.get("User-Agent", "")
                    self.server.store.check_client_version(agent)
                    self.send(200, self.server.store.upload_local_guest(self.body(), client_build_id(agent)))
                    return
                public_read = (path in ("/health", "/api.json", "/api/discover", "/discover", "/discover.js", "/theme.css")
                               or path.startswith(("/levels", "/downloads/", "/api/profiles/")))
                if self.command != "GET" or not public_read:
                    raise ApiError(403, "Local guest mode does not expose account, moderation or update endpoints.")
            # Recovery downloads must be handled before any client-version or
            # account policy so blocked and legacy clients can still update.
            release_name = None
            if self.command == "GET" and path == "/update-manifest.json":
                manifest_url = self.server.get_updater_config()["manifest_url"]
                if manifest_url:
                    self.redirect(manifest_url)
                    return
                release_name = "update-manifest.json"
            elif self.command == "GET" and re.fullmatch(r"/releases/[A-Za-z0-9_-][A-Za-z0-9_.-]*\.(exe|msi|zip|apk|aab)", path):
                release_name = path.rsplit("/", 1)[1]
            if release_name:
                file = (self.server.releases / release_name).resolve()
                if file.parent != self.server.releases or not file.is_file():
                    raise ApiError(404, "Release file not published.")
                with file.open("rb") as stream:
                    self.send_response(200)
                    self.send_header("Content-Type", "application/json" if release_name.endswith(".json") else "application/octet-stream")
                    self.send_header("Content-Length", str(os.fstat(stream.fileno()).st_size))
                    self.send_header("X-Content-Type-Options", "nosniff")
                    self.end_headers()
                    while chunk := stream.read(65536):
                        self.wfile.write(chunk)
                return
            if path == "/api.json" or path.startswith("/api/") or path.startswith("/levels"):
                self.server.store.check_client_version(self.headers.get("User-Agent", ""))
            token = self.headers.get("Authorization", "")
            token = token[7:] if token.startswith("Bearer ") else ""
            if path in ("/maze-connect", "/maze-connect.js", "/maze-redeem"):
                self.handle_maze_auth(path, token)
                return
            # Legacy level URLs are public reads; credentials are only accepted in headers/body.
            if self.command == "GET" and path == "/health":
                with self.server.store.connect() as db:
                    db.execute("SELECT id FROM users LIMIT 1").fetchone()
                self.send(200, {"status": "ok", "api_version": 1, "local_guest": self.server.local_mode})
                return
            if self.command == "GET" and path == "/api.json":
                self.send(200, {"name": "Dorfplatformer custom server", "api_version_id": 1,
                                "level_server_url": self.server.public_url,
                                "account_manager_url": "" if self.server.local_mode else "/",
                                "auth": "none (local guest)" if self.server.local_mode else "opaque bearer sessions",
                                "local_guest": self.server.local_mode,
                                "level_reactions": None if self.server.local_mode else "/levels/<id>/vote",
                                "level_search": "/levels.json?metadata=true&q=...",
                                "creator_profiles": "/api/profiles/<username>",
                                "discovery": "/discover",
                                "windows_update_manifest_url": self.server.get_updater_config()["manifest_url"] or "/update-manifest.json",
                                "server_update": {
                                    "endpoint": "/api/server/update",
                                    "configured": False if self.server.local_mode else self.server.get_server_update_status()["configured"],
                                    "requires": "moderator bearer token",
                                }})
                return
            if self.command == "POST" and path.startswith("/api/auth/"):
                self.server.throttle(self.client_address[0])
                self.send(200, self.server.store.auth(path.rsplit("/", 1)[1], self.body(), token))
                return
            if path == "/api/server/update":
                user = self.server.store.require_moderator(token)
                if self.command == "GET":
                    self.send(200, self.server.get_server_update_status())
                    return
                if self.command == "PUT":
                    self.body()
                    self.send(202, self.server.trigger_server_update(user))
                    return
                raise ApiError(405, "Use GET for status or PUT to trigger an update.")
            rating = re.fullmatch(r"/levels/([A-Za-z0-9_-]{1,160})/difficulty", path)
            if rating:
                if self.command != "PUT":
                    raise ApiError(405, "Use PUT to set difficulty.")
                self.send(200, self.server.store.rate_difficulty(rating[1], self.body(), token))
                return
            vote = re.fullmatch(r"/levels/([A-Za-z0-9_-]{1,160})/vote", path)
            if vote:
                if self.command != "PUT":
                    raise ApiError(405, "Use PUT to vote.")
                self.send(200, self.server.store.vote_level(vote[1], self.body(), token))
                return
            download = re.fullmatch(r"/downloads/([a-f0-9]{32})", path)
            if download:
                if self.command != "GET":
                    raise ApiError(405, "Use GET to download a published level.")
                agent = self.headers.get("User-Agent", "")
                self.server.store.check_client_version(agent)
                build = (client_build_id(agent) or 1) if agent.startswith("DF-New/") else None
                data, level_id = self.server.store.download_published_level(download[1], build, token)
                # IDs are normally restricted at upload/import; do not put arbitrary
                # legacy database strings into a response header.
                filename = level_id if LEVEL_ID.fullmatch(level_id) else "level"
                self.send(200, data.encode("utf-8"), "application/octet-stream",
                          attachment=filename + ".bnnlvl")
                return
            if path == "/api/profile":
                if self.command != "GET":
                    raise ApiError(405, "Use GET to view your account profile.")
                self.send(200, self.server.store.own_profile(token))
                return
            profile = re.fullmatch(r"/api/profiles/([A-Za-z0-9_-]{3,48})", path)
            if profile:
                if self.command != "GET":
                    raise ApiError(405, "Use GET to view a creator profile.")
                self.send(200, self.server.store.public_profile(profile[1]))
                return
            discover = path == "/api/discover"
            match = re.fullmatch(r"/levels(?:/([A-Za-z0-9_-]{1,160})(/data)?)?\.json", "/levels.json" if discover else path)
            if match:
                body = self.body() if self.command == "PUT" else {}
                build = client_build_id(self.headers.get("User-Agent", ""))
                query = parse_qs(url.query, keep_blank_values=True)
                if discover and self.command != "GET":
                    raise ApiError(405, "Use GET to discover levels.")
                paginated = discover or any(key in query for key in ("page", "page_size", "filter", "q", "author"))
                def page_number(key, default):
                    values = query.get(key, [str(default)])
                    if len(values) != 1 or not re.fullmatch(r"[0-9]{1,10}", values[0]):
                        raise ApiError(400, "Invalid pagination parameter: " + key)
                    return int(values[0])
                if paginated and (self.command != "GET" or match[1]):
                    raise ApiError(400, "Pagination is only supported for level lists.")
                for key in ("filter", "q", "author"):
                    if len(query.get(key, [""])) != 1:
                        raise ApiError(400, "Specify one value for " + key + ".")
                result = self.server.store.levels(self.command, match[1], bool(match[2]),
                          query.get("shallow") == ["true"], body, token,
                          metadata=discover or query.get("metadata") == ["true"],
                          client_version=None if discover else ((build or 1) if self.command == "GET" else build),
                          page=page_number("page", 0) if paginated else None,
                          page_size=page_number("page_size", 10) if paginated else 10,
                          difficulty_filter=query.get("filter", ["all"])[0],
                          search=query.get("q", [""])[0], author=query.get("author", [""])[0])
                self.send(200, result)
                return
            static = {"/": ("index.html", "text/html; charset=utf-8"),
                      "/account-manager.html": ("index.html", "text/html; charset=utf-8"),
                      "/account-manager.js": ("account-manager.js", "text/javascript; charset=utf-8"),
                      "/theme.css": ("theme.css", "text/css; charset=utf-8"),
                      "/discover": ("discover.html", "text/html; charset=utf-8"),
                      "/discover.js": ("discover.js", "text/javascript; charset=utf-8")}
            if self.command == "GET" and path in static:
                file, mime = static[path]
                # Full checkouts use the editable pages; server-only deployments
                # include a bundled copy beside this module.
                asset = ROOT / "pages" / file
                if not asset.is_file():
                    asset = Path(__file__).resolve().parent / "web" / file
                self.send(200, asset.read_bytes(), mime)
                return
            raise ApiError(404, "Not found.")
        except ApiError as error:
            payload = {"message": error.message}
            if error.code:
                payload.update(code=error.code, **error.details)
            self.send(error.status, {"error": payload})
        except (BrokenPipeError, ConnectionResetError, TimeoutError):
            return
        except Exception:
            logging.exception("Request failed")
            self.send(500, {"error": {"message": "Internal server error."}})

    do_GET = handle_api
    do_POST = handle_api
    do_PUT = handle_api
    do_DELETE = handle_api


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default=os.environ.get("HOST", "127.0.0.1"))
    parser.add_argument("--port", type=int, default=int(os.environ.get("PORT", "8080")))
    parser.add_argument("--database", default=None)
    parser.add_argument("--local-mode", action="store_true", help="Private LAN guest server; no account login. Uses a separate local database by default.")
    parser.add_argument("--public-url", default=os.environ.get("PUBLIC_URL", ""))
    parser.add_argument("--releases", default=os.environ.get("RELEASES_PATH", str(ROOT / "server/releases")))
    parser.add_argument("--update-manifest-url",
                        default=os.environ.get("UPDATE_MANIFEST_URL", DEFAULT_UPDATE_MANIFEST_URL),
                        help="Redirect /update-manifest.json to this URL. Use an empty value to serve server/releases/update-manifest.json.")
    parser.add_argument("--server-update-command", default=os.environ.get("SERVER_UPDATE_COMMAND", ""),
                        help="Fixed command moderators may trigger from the game to update the server.")
    parser.add_argument("--server-update-cwd", default=os.environ.get("SERVER_UPDATE_CWD", str(ROOT)),
                        help="Working directory for --server-update-command.")
    parser.add_argument("--server-update-timeout", type=int,
                        default=int(os.environ.get("SERVER_UPDATE_TIMEOUT", "900")), metavar="SECONDS",
                        help="Maximum update command duration (1-86400 seconds, default 900).")
    parser.add_argument("--admin-port", type=int, default=int(os.environ.get("ADMIN_PORT", "8081")))
    parser.add_argument("--no-dashboard", action="store_true")
    parser.add_argument("--admin-key-file", default=os.environ.get("ADMIN_KEY_FILE", ""))
    parser.add_argument("--maze-key", default=os.environ.get("PROJECT3D_MAZE_KEY", ""),
                        help="Use an existing Ed25519 PEM key instead of the generated default.")
    parser.add_argument("--no-maze-auth", action="store_true", help="Disable Project 3D maze sign-in.")
    parser.add_argument("--maze-database", default=os.environ.get("PROJECT3D_MAZE_DATABASE", ""),
                        help="Outstanding maze tokens database, defaults to a file beside the key.")
    parser.add_argument("--maze-public-key", action="store_true", help="Print the maze verification key and exit.")
    args = parser.parse_args()
    if args.database is None:
        args.database = str(ROOT / "server/data/local.sqlite3") if args.local_mode else os.environ.get(
            "DATABASE_PATH", str(ROOT / "server/data/game.sqlite3"))
    if args.local_mode:
        if not local_address(args.host):
            parser.error("--local-mode requires localhost or a private IPv4 bind (not 0.0.0.0).")
        if args.public_url or args.server_update_command or args.maze_key or args.maze_public_key or args.maze_database:
            parser.error("--local-mode cannot use public URL, server updates or maze authentication.")
        if Path(args.database).resolve() == (ROOT / "server/data/game.sqlite3").resolve():
            parser.error("--local-mode requires a separate database from the default public server.")
        args.no_maze_auth = True
    if not 1 <= args.server_update_timeout <= 86400:
        parser.error("--server-update-timeout must be from 1 to 86400 seconds")
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")
    maze_tokens = None
    explicit_maze_settings = args.maze_key or args.maze_public_key or args.maze_database
    if args.no_maze_auth and explicit_maze_settings:
        parser.error("--no-maze-auth cannot be combined with maze key or database settings.")
    if not args.no_maze_auth:
        try:
            from maze_auth import MazeTokens, load_or_create_signing_key, load_signing_key, public_key_hex
            key_path = Path(args.maze_key) if args.maze_key else Path(args.database).parent / "project3d-signing.pem"
            key = load_signing_key(key_path) if args.maze_key else load_or_create_signing_key(key_path)
            if args.maze_public_key:
                print(public_key_hex(key))
                return
            database = Path(args.maze_database) if args.maze_database else key_path.with_suffix(".sqlite3")
            if database.resolve() == Path(args.database).resolve() or database.resolve() == key_path.resolve():
                parser.error("Use a separate database for outstanding maze tokens.")
            maze_tokens = MazeTokens(key, database)
        except ImportError:
            message = "Install Project 3D maze auth dependencies from server/requirements-maze.txt."
            if explicit_maze_settings:
                parser.error(message)
            logging.warning("Maze sign-in disabled. %s", message)
        except (OSError, ValueError, TypeError, sqlite3.Error) as error:
            parser.error(f"Could not initialize Project 3D maze auth: {error}")
    server = GameServer((args.host, args.port), args.database, args.public_url, args.releases,
                        args.update_manifest_url, args.server_update_command, args.server_update_cwd,
                        server_update_timeout=args.server_update_timeout, maze_tokens=maze_tokens, local_mode=args.local_mode)
    logging.info("Game server listening on %s:%s", args.host, server.server_port)
    dashboard = None
    dashboard_thread = None
    rollout_stop = threading.Event()
    if not args.local_mode:
        rollout_thread = threading.Thread(target=minimum_500_worker, args=(server.store, rollout_stop),
                                          name="minimum-build-rollout", daemon=True)
        rollout_thread.start()
    try:
        if not args.no_dashboard:
            # The embedded Windows Python runtime does not add the script directory.
            sys.path.insert(0, str(Path(__file__).resolve().parent))
            from admin_dashboard import AdminServer, load_admin_key
            key_file = Path(args.admin_key_file) if args.admin_key_file else Path(args.database).parent / "admin-key"
            key = load_admin_key(key_file)
            dashboard = AdminServer(("127.0.0.1", args.admin_port), args.database, key)
            dashboard.updater_defaults = server.get_updater_config()
            dashboard_thread = threading.Thread(target=dashboard.serve_forever, daemon=True)
            dashboard_thread.start()
            logging.info("Admin dashboard: http://127.0.0.1:%s (key file: %s)", dashboard.server_port, key_file)
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        rollout_stop.set()
        if dashboard:
            dashboard.shutdown()
            dashboard.server_close()
        if dashboard_thread:
            dashboard_thread.join()
        server.server_close()


if __name__ == "__main__":
    main()
