"""RFC 6238 interoperable SHA-1 TOTP, six digits and 30-second periods."""
import base64
import hashlib
import hmac
import re
import secrets
from urllib.parse import quote, urlencode

def new_secret():
    return base64.b32encode(secrets.token_bytes(20)).decode("ascii")

def totp(secret, counter):
    key = base64.b32decode(secret, casefold=False)
    digest = hmac.new(key, counter.to_bytes(8, "big"), hashlib.sha1).digest()
    offset = digest[-1] & 15
    value = int.from_bytes(digest[offset:offset+4], "big") & 0x7fffffff
    return f"{value % 1000000:06d}"

def matching_counter(secret, code, now, last=-1):
    if not isinstance(code, str) or not re.fullmatch(r"[0-9]{6}", code):
        return None
    current = int(now)//30
    for counter in (current, current-1, current+1):
        if counter >= 0 and counter > last and hmac.compare_digest(totp(secret, counter), code):
            return counter
    return None

def provisioning_uri(secret, email):
    issuer = "Dorfplatformer Timetravel"
    return "otpauth://totp/" + quote(issuer + ":" + email, safe="") + "?" + urlencode({
        "secret": secret, "issuer": issuer, "algorithm": "SHA1", "digits": 6, "period": 30
    })

def recovery_code():
    return secrets.token_hex(16)

def recovery_digest(code):
    if not isinstance(code, str) or not re.fullmatch(r"[0-9a-fA-F]{32}", code):
        return None
    return hashlib.sha256(code.lower().encode("ascii")).hexdigest()

def seed_cipher(database, create=False):
    """Encrypt seeds with a deployment key outside SQLite.

    An operator can supply DF_TOTP_KEY (a Fernet key), or keep the generated
    key file beside the database. A missing key must never be regenerated for
    an existing enrolled account.
    """
    import os
    from pathlib import Path
    from cryptography.fernet import Fernet
    configured = os.environ.get("DF_TOTP_KEY")
    if configured:
        return Fernet(configured.encode("ascii"))
    path = Path(str(database) + ".totp.key")
    if create and not path.exists():
        key = Fernet.generate_key()
        # Called while the database write transaction is locked.
        fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(fd, "wb") as stream:
            stream.write(key + b"\n")
            stream.flush()
            os.fsync(stream.fileno())
    return Fernet(path.read_bytes().strip())
