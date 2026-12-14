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
