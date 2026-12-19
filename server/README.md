# Custom game server

The server replaces Firebase Authentication, Firebase level storage and the
separately hosted account manager. Accounts, sessions and levels live in one
SQLite database. The base server needs no cloud keys or third-party Python packages.

Run from the repository root with Python 3.11 or newer:

    python server/game_server.py

Open http://critique-unsmooth.tun.ply.gg:49642 to create an account, then sign in inside the game.
The game defaults to this address. On a physical Android device, localhost is
the phone: use your computer's LAN address and run with --host 0.0.0.0, or use
adb reverse tcp:8080 tcp:8080 for USB development. The Android emulator can use
http://10.0.2.2:8080.

Set assets/config.json's level_server_url, level_api_url and account_manager_url
to the server address; also set settings.network.level_server_url in
assets/client_settings.json before packaging. Existing saved Firebase endpoints
are migrated to the configured server and old login tokens are cleared.
Users need new accounts. Import old levels with the operator command below; passwords and accounts are not imported.

Configuration (CLI flags override environment variables):
- --host / HOST: bind address, default 127.0.0.1.
- --port / PORT: port, default 8080.
- --database / DATABASE_PATH: defaults to server/data/game.sqlite3.
- --public-url / PUBLIC_URL: advertised HTTPS address.

For deployment, put the server behind an HTTPS reverse proxy and keep port 8080
private. The included Docker Compose and Caddy config provide HTTPS when DOMAIN
points to the host and ports 80/443 are reachable. Run:
    DOMAIN=game.example.com docker compose -f server/compose.yaml up -d --build
Set the game's configured URLs to https://game.example.com before building.
This repository does not provision a host, DNS or certificates itself.

## Authenticator-app two-factor authentication

Update the server before deploying the new game client. Existing accounts remain
unchanged unless they enable the optional feature in Settings > Account > Open
Account Manager / Two-Factor Authentication. Enroll using a manual setup key
or the otpauth link, then confirm a current six-digit code. Keep the eight
single-use recovery codes private and safe. A protected account must use the
new client (older clients cannot complete two-factor login).

Use HTTPS for the account manager and game server; the game refuses to send
authenticator codes to HTTP endpoints. Configure the HTTPS URL in the game and
reverse proxy before enabling 2FA. The bundled Compose deployment already
installs cryptography; standalone deployments must install
`python -m pip install -r server/requirements-maze.txt` for authenticator support.

Seeds are encrypted using Fernet and a dedicated deployment key. Set the
optional DF_TOTP_KEY environment variable to a securely generated Fernet key,
or let the server create a restricted `<database>.totp.key` file on enrollment.
Preserve that key securely and separately from the database backup: losing it
will prevent existing authenticator logins. Never publish either. Public
maintenance snapshots do not contain authenticator seeds or recovery codes.
Recovery codes are stored as hashes; TOTP replay is rejected and five incorrect
codes trigger a five-minute account rate limit. Enabling or disabling 2FA
revokes existing sessions. Account security changes require the password and
second factor when enabled.

## Project 3D maze sign-in

TimeTravel can serve Project 3D maze sign-in and token redemption on its
existing public address and port. The merged server uses the same TimeTravel
accounts, session store, and sign-in rate limits. It keeps outstanding 12-hour,
single-use maze tokens in a separate SQLite file.

Install the maze auth dependency, then start TimeTravel with your usual options.

    python -m pip install -r server/requirements-maze.txt
    python server/game_server.py
    python server/game_server.py --maze-public-key

The first startup generates a random Ed25519 key named `project3d-signing.pem`
beside the TimeTravel database. Later startups reuse it. Keep the data directory
or Docker volume to preserve the key. The Docker image includes the dependency
and generates the default key in its persistent `/data` volume.

If you already configured a key, keep passing `--maze-key` or setting
`PROJECT3D_MAZE_KEY` to preserve the public key your builds use.
Use `--no-maze-auth` to disable maze sign-in.

Set `PROJECT3D_ACCOUNT_URL` to your TimeTravel address
(`http://critique-unsmooth.tun.ply.gg:49642/` for the default public server)
and `PROJECT3D_ACCOUNT_PUBLIC_KEY` to the printed key in the Project 3D build
configuration. The public address serves `/maze-connect`, `/maze-connect.js`
and `/maze-redeem` alongside the existing TimeTravel routes. Forward all
three to TimeTravel if your proxy uses a route list. You can then stop the
standalone Project 3D bridge. HTTP remains supported and transmits browser
sign-in credentials without encryption.


Persistence: keep the data directory or Docker volume across updates.
Stop the server before copying the database for a backup (include any -wal and
-shm files), or use SQLite's online backup API. Never publish the database.
SQLite transactions protect account uniqueness and level ownership. Ownership
uses immutable account IDs, so renaming an account retains its levels.

API:
- POST /api/auth/register: email, password (10–256 chars), displayName.
- POST /api/auth/login: email, password, code (required when authenticator is enabled).
- POST /api/auth/lookup: Bearer token, or idToken in JSON.
- POST /api/auth/update: Bearer token, currentPassword, displayName/password, code if enabled.
- POST /api/auth/totp-start: Bearer token, currentPassword; returns setup key and otpauth URI valid for 10 minutes.
- POST /api/auth/totp-confirm: Bearer token, currentPassword, six-digit code; returns a new session and eight single-use recovery codes.
- POST /api/auth/totp-disable: Bearer token, currentPassword, valid authenticator or recovery code; returns a new session.
- POST /api/auth/logout: Bearer token.
- GET /levels.json?shallow=true: object mapping level IDs to true.
- GET /levels.json?metadata=true&page=0&page_size=10&filter=all: one page of compatible level metadata.
- GET /levels/<id>.json: full level; GET /levels/<id>/data.json: JSON string.
- PUT /levels/<id>.json: Bearer token, name, data, optional api_version_id.
- PUT /levels/<id>/vote: Bearer token, {"vote":"like"|"dislike"|"clear"}.
- DELETE /levels/<id>.json: Bearer token, owner only.
- GET /health and GET /api.json: health and service descriptor.

Login returns idToken, localId, email, displayName, expiresIn. These response
field names preserve the game's parser; tokens are generated by this server,
stored hashed and expire after 30 days. Password changes and username changes
revoke existing sessions. Level owner and timestamps come from the server,
never from untrusted upload fields. Public levels can be read without login.
Level lists and downloads only include levels whose upload version ID is less
than or equal to the requesting game's compiled build ID. Direct requests for
incompatible levels return HTTP 426 without increasing the download count.
The rule covers shallow lists, metadata lists, full objects, and raw level data.
Official clients send their build in `User-Agent` (including Alpha/Beta version
labels); the server also records that build as the upload's `api_version_id`.
For clients without a recognized build, reads use legacy version ID 1 and uploads
use the payload's positive numeric `api_version_id` (or `level_api_version_id`),
defaulting to 1. Stored nonnumeric version IDs cannot be downloaded over HTTP.

Paginated lists return `{ "levels": { "id": { ... } }, "page": 0,
"page_size": 10, "total": 22, "page_count": 3 }`. Pages start at zero, and
`page_size` accepts 1–100 (default 10). Filters are `all`, `easy` (1–3), `medium`
(4–6), `hard` (7–9), and `unrated`. Version and difficulty checks happen before
counting and selecting a page. Requests beyond the last page return the last
available page; an empty list returns page 0 with `page_count: 1`. Omitting all
pagination parameters keeps the existing response format. New game clients cache all compatible level metadata in batches of up to 100 and
index it locally for search, creator and difficulty filters, and pagination.
Level contents are still downloaded only when requested. Cached metadata is
refreshed on demand or after expiry, and remains usable if refresh fails.

Writes are limited to 2 MiB per request and 100 levels per account. Account
routes allow 20 requests per minute per peer IP. Behind a proxy this is a shared
limit; add per-client rate limiting at the proxy when hosting many players.
Passwords use salted scrypt. Browser sessions are stored only for the tab.

This version provides accounts and asynchronous level sharing, not realtime
multiplayer or email verification/password recovery. Do not advertise email
ownership as verified. A forgotten password requires an operator-managed
recovery process; there is no insecure public reset endpoint.

Tests:
    python -m unittest discover -s server -p "test_*.py" -v

The server uses Python's standard HTTP implementation with bounded concurrency;
load-test for the expected player count before public rollout.


Automatic updates: by default the server redirects /update-manifest.json to
https://benno111.github.io/Dorfplatformer-API/update-manifest.json, and packaged
game configs use that same manifest URL. Existing clients that still point at a
custom server's /update-manifest.json automatically follow the redirect.

Moderator-triggered server updates are disabled until the operator configures a
fixed command:
    SERVER_UPDATE_COMMAND="/path/to/update-server.sh" python server/game_server.py
or:
    python server/game_server.py --server-update-command /path/to/update-server.sh
The in-game Account settings page exposes Update Server. Only accounts with the
moderator role can trigger it. The game never sends a shell command; it only
asks the server to run the operator-configured command in the background.
Use --server-update-cwd or SERVER_UPDATE_CWD to choose the command's working
directory. Wrap complex update flows such as git pull, docker compose pull/up,
or service restarts in a script and point SERVER_UPDATE_COMMAND at that script.
Requests are audited in the server database as server_update_requested and
server_update_succeeded/server_update_failed.

The local operator dashboard also has a Server updater configuration panel:

1. Open the localhost dashboard and unlock it with the local admin key.
2. Choose Enabled or Disabled for moderator-triggered updates.
3. Enter an executable or interpreter, such as /usr/bin/bash or a Python executable.
   Put each argument on its own line. For a shell script, the first argument is
   the script path. Spaces are literal; do not add shell quotes around paths.
4. Select an existing working directory and a timeout from 1 to 86400 seconds.
5. Set the client update-manifest URL, or leave it empty for local release hosting.
6. Use Validate without running, then Save updater settings. Neither runs a command.

Saved settings live in the game database and override the startup command,
directory, timeout, and manifest settings. The public server reads changes live,
including when the dashboard runs as a separate process against the same database.
An update already in progress retains its original settings. Disabling the
updater prevents future moderator requests; it does not cancel an active update.
Reload settings / activity displays the most recent update request or result.
The command is launched directly, without a shell; use an interpreter and script
for multi-step updates. Configure paths that exist in both containers when using
the separate Docker admin profile, and mount any operator scripts at those paths.

Configuration and validation endpoints are available only through the authenticated
loopback dashboard: GET/POST /admin/api/updater and POST /admin/api/updater/validate.
They are unavailable on the public API and cannot be changed with a moderator token.
Before any dashboard configuration is saved, --server-update-timeout or
SERVER_UPDATE_TIMEOUT selects the command timeout (default 900 seconds).

Optional local update hosting: start the server with --update-manifest-url ""
(or UPDATE_MANIFEST_URL="") and put update-manifest.json plus release installers
in server/releases (or --releases / RELEASES_PATH). The server then exposes the
local manifest at /update-manifest.json and installers at /releases/<filename>.
Until a local manifest is published, update checks report that it is unavailable.
An example manifest:
    {"version":"2.3.2","version_id":28,
     "installer_url":"https://game.example.com/releases/game-setup.exe",
     "notes":"Release notes"}
For Docker, populate the game-releases volume with these operator-published
files. The HTTP API cannot publish or alter executables.


To update all packaged server URLs together:
    python server/configure_game.py https://game.example.com
Then rebuild the game. This preserves unrelated app settings.


Import levels from the old server:

1. Start the custom server and create the account that will own the imports.
2. Preview the import (replace admin with that account's username):
       python server/import_levels.py --owner admin --dry-run
3. Import:
       python server/import_levels.py --owner admin

The default source is the previous timetravel-server-default Firebase database.
Only GET requests are sent to it; the old levels are never changed or deleted.
Use --source https://your-old-database.example for a different source, or:
    python server/import_levels.py --owner admin --file old-export.json

Files can contain either the /levels.json response or a complete Firebase
database export with a levels node. Use --database /path/to/game.sqlite3 to
select the destination. DATABASE_PATH is also supported. The database and
destination account must already exist. With the portable workspace runtime,
replace python with .\.tools\python-server\python.exe.

Existing level IDs are always skipped, never overwritten or reassigned.
IDs, names, raw level text, API versions and upload timestamps are retained;
missing names default to the ID, missing API versions to 1, and missing
timestamps to 0. Invalid entries are reported and skipped. A database error
rolls back the entire batch. The JSON report lists imported, skipped and
failed entries; dry runs list would_import without inserting any data.
Exit codes: 0 = success, 1 = fatal error, 2 = some records were invalid.

Ownership is assigned explicitly. The original author is kept in the
level_imports provenance table; public ownership belongs to the selected
new account. To assign different authors to different existing accounts, use
--owner-map owners.json, for example:
    {"old-author": "new_username", "another-author": "another_username"}
Unmapped authors use --owner. Unknown destination accounts abort the import.
Legacy names never automatically grant ownership to a newly registered user.
This operator import bypasses the normal 100-level upload quota so that a full
archive can be migrated; normal authenticated upload limits still apply.

If the old database requires authentication, set LEGACY_SERVER_TOKEN in the
environment before running the importer. Authenticated downloads require HTTPS,
do not follow redirects, and never print the token. --token-env changes the
environment-variable name. Exports are limited to 128 MiB by default; use
--max-bytes to raise that limit and --timeout to change the 30-second timeout.

Docker (after rebuilding the image):
    docker compose -f server/compose.yaml exec game python server/import_levels.py --owner admin --dry-run
Remove --dry-run to import into the mounted game-data volume.
Difficulty ratings and moderators:

Shared levels start Unrated. A moderator can assign an integer from 1 (easiest)
to 9 (hardest). The game shows this rating in the shared-level list on desktop
and Android. Local and built-in campaign levels have no server rating.

Grant a moderator role to an existing account from the server host:
    python server/moderators.py --grant USERNAME
Revoke it:
    python server/moderators.py --revoke USERNAME
Both commands support --database and DATABASE_PATH. No public endpoint grants
roles. Existing sessions lose rating permission immediately when access is
revoked; account registration and profile updates cannot grant moderator roles.

Reload the account manager after a role change. Moderators see a Level difficulty
panel: refresh levels, choose a level, select Unrated or 1-9, and set its difficulty.
The API is PUT /levels/<id>/difficulty with a Bearer token and {"difficulty": 5}.
Moderators can clear an existing rating with {"difficulty": 0}; the stored rating
is removed and the response returns difficulty as null (Unrated).
GET /levels.json?metadata=true returns level metadata and difficulty without
downloading all level content. Full level responses also include difficulty;
null means Unrated. Existing shallow-list and data-download formats still work.
Metadata and full level responses also include server-owned downloads, likes and
dislikes. Downloads increment on GET /levels/<id>/data.json. Signed-in players
can set one like or dislike per level with PUT /levels/<id>/vote, or clear their
vote; changing a vote updates the aggregate counts.

Ordinary uploads cannot set difficulty, downloads, likes or dislikes, even when
the uploader owns the level.
Changing a level's content clears its rating for moderator review; changing only
its name preserves the rating. Imported levels start Unrated. Ratings and roles
are persisted in SQLite; existing databases get the new tables automatically.
Moderator identity and rating time are recorded with each current rating.
Game lists refresh when reopened. No difficulty changes are trusted from local
level files, upload payloads, or the old server's imported metadata.

For Docker, rebuild the image and run:
    docker compose -f server/compose.yaml exec game python server/moderators.py --grant USERNAME

Local administration dashboard:

Starting python server/game_server.py now also starts the dashboard at
http://127.0.0.1:8081. Use --admin-port to choose another local port, or
--no-dashboard to start only the public game API. The dashboard refuses to bind
to any address other than 127.0.0.1. It is not served through the public game port.

On first start, a random admin key is saved beside the database in admin-key.
The console prints the file path, not the key. Read that local file and enter
the key into the dashboard. For the default Windows setup:
    Get-Content server/data/admin-key
The key stays in browser memory, not browser storage. Locking or reloading the
page clears access. ADMIN_KEY can supply an existing key of at least 32 ASCII
characters; ADMIN_KEY_FILE or --admin-key-file selects a key-file location.
Restart after changing the key. Keep this key private: it grants operator access.

Dashboard features:
- Search and page through players and levels.
- Grant and revoke moderator access with a recorded reason.
- Issue warnings, or suspend uploads temporarily/permanently; lift suspensions.
- View level content and download it for review.
- Rate levels 1-9 after signing in as a moderator.
- Delete any shared level with a reason and a confirmation.
- Review the latest 50 moderation events.

Upload suspensions apply immediately to existing sessions, new uploads, and
updates of existing levels. They expire automatically when their time passes.
Players can still sign in, play, download, and remove their own levels.
Warnings and suspension reasons appear in the player's account manager.
Actions target account IDs, so changing a username does not evade a suspension.
Deleting a shared level also removes its rating and import provenance; local
downloaded copies are unaffected. Deletion is permanent. Audit history remains.

The admin key permits role management and player/level administration, but a
real moderator session is still required for difficulty ratings. The rating
records that moderator as its author. Public API calls cannot assign moderator
roles or issue punishments. The dashboard validates Host/Origin headers and
requires the admin key on every API request.

Docker on Linux:
    DOMAIN=game.example.com docker compose -f server/compose.yaml --profile admin up -d --build
The optional admin service uses host networking with an enforced loopback-only
listener; no admin port is published. The game-data volume is shared with the
game service. Read the key with:
    docker compose -f server/compose.yaml exec admin cat /data/admin-key
Open http://127.0.0.1:8081 on the server host. For a remote host, use an SSH
tunnel to its localhost port, for example ssh -L 8081:127.0.0.1:8081 user@host.
The Docker admin profile requires host-network support; on Windows, run the
Python server natively for localhost dashboard access. The default Docker game
service runs without a dashboard until the admin profile is enabled.

You can also run only the dashboard against an existing database:
    python server/admin_dashboard.py --database /path/to/game.sqlite3
Do not start this alongside another dashboard on the same port.


### Client version blacklist

The minimum supported compiled build ID defaults to **239**. The dashboard's
Minimum allowed build bar and numeric field edit this threshold; Apply minimum
saves the setting and reason, records the change in history, and immediately
blocks official clients below it with HTTP 426. Legacy clients are also blocked
while a minimum is enabled. Build 239 itself is allowed unless individually
blacklisted. This setting persists across restarts and is initialized to 239
on both new and upgraded databases. Set it to 0 to disable the minimum check.

`GET /update-manifest.json` (redirected or locally hosted) and published
`GET /releases/...` installers are always served before version and account
checks. Legacy clients, clients below the minimum, and individually blocked
builds can update without signing in, including with an expired session token.

Individual blocks still apply independently of the minimum. Builds 1–26 and
`legacy` are also blacklisted by the earlier pre-2.3.1 policy. Existing block
reasons and dashboard unblocks are preserved; unblocking an individual build
does not bypass the minimum threshold.

Open the local dashboard at `http://127.0.0.1:8081` and use **Client version blacklist**. Enter the numeric compiled build ID (currently `28`, version `2.3.2`) and a reason, then choose Block version or Unblock version. Changes persist in SQLite and appear in moderation history. Blocking applies immediately to account and level requests, including existing sessions, with HTTP 426 and the reason. Local/offline play is unaffected.

Desktop builds embed `version` and `version_id` from `assets/config.json` into `BuildInfo.h` at CMake configuration time. Android's build fixer generates the same native constants and synchronizes Gradle's compiled `BuildConfig` values. Increase `version_id` for every release and rebuild; editing the installed config cannot change the displayed or reported client version. Clients send `DF-New/2.3.2 (build/28)` as their User-Agent.

Use `legacy` to block older official clients that send the old `DF-New/1.0` or `DF-New/1.0-android` identity. Browsers and unidentified/custom clients remain compatible; this tool is version compatibility control, not an anti-cheat or authentication boundary, since modified clients can spoof their identity. Account management in the browser, the private dashboard, health checks, and update manifests/downloads remain available for recovery.


### Account manager page

The public server serves the account manager at `/` and `/account-manager.html`.
It supports creating accounts, signing in, changing usernames and passwords,
and signing out using this server's account API.

When deploying only the `server` directory, include its `web` subdirectory
(`index.html`, `account-manager.js`, and `theme.css`) and restart the server.
Full repository checkouts use `pages` first; `server/web` is the bundled fallback.
After editing those three files in `pages`, copy them to `server/web` as well.

### Level discovery and creator profiles

- `GET /levels.json?metadata=true&q=crystal&author=creator&page=0&page_size=10&filter=all` searches level names, IDs and creator usernames with case-insensitive ASCII substring matching. The optional author is an exact case-insensitive username. Existing game-build compatibility and difficulty filters still apply. Search is literal (not a wildcard expression), limited to 160 characters, and paginated before level data is fetched.
- `GET /api/discover` supports the same filters and always returns paginated metadata (no level data), across published build versions for web browsing.
- `GET /api/profiles/<username>` returns only public creator username, published level count, downloads, likes and dislikes; accounts with no published levels return 404. Statistics are derived from existing server-owned records. No email, tokens or private account data are returned.
- `/discover` provides a browser interface. The game Online Levels menu supports search, clearing search, viewing creator profiles in the browser, and browsing more levels by the same creator.

Each published level has a persistent, server-generated `download_url` (relative to the server origin), backed by the `level_download_links` table. Existing levels are backfilled at startup; future uploads and imports receive a link automatically. Links are unchanged by reuploads, level renames, account renames or server restarts. Deleting a level invalidates its link, even when its level ID is later reused. Browser downloads return a .bnnlvl attachment and increment the existing download counter; official clients retain their build compatibility policy. No session token is included. The database must be retained and backed up to preserve these links.

### Maintenance-only backup

Docker Compose starts a public snapshot exporter and a read-only maintenance server. The exporter refreshes an isolated SQLite snapshot every 60 seconds; failed exports retain the previous snapshot. Only public levels, creator usernames, aggregate stats, stable download IDs and build compatibility policy are copied. Emails, credentials, sessions, voting identities and administrator data are not copied. The backup service has no primary database access at all. The trusted exporter runs on the primary side, opens the primary database in SQLite read-only/query-only mode, and requires directory access for WAL shared-memory sidecar files.

Caddy uses the primary service normally, checks /health every five seconds, and falls back on proxy connection/unavailable errors (502/503/504). It strips authorization and cookies from fallback GET requests and rejects non-GET fallback requests with HTTP 503 rather than replaying writes. The maintenance service serves the notice on the web root and account pages; existing game level list, search and download routes remain read-only. Downloads during maintenance do not modify counters. The native Online Levels page displays a maintenance notice. On recovery Caddy resumes primary routing after its health check succeeds. A normal application-level 503 from the primary is not automatically redirected.

For an independent backup host, copy the public snapshot atomically to the backup machine and run `python server/maintenance_server.py serve --snapshot /path/to/levels.sqlite3`. Use `python server/maintenance_server.py export --database /path/to/game.sqlite3 --snapshot /path/to/levels.sqlite3` on the primary side, then transfer only that snapshot over a trusted channel. Configure an independently hosted reverse proxy/load balancer with the primary and backup addresses; use HTTPS/private networking. The included Compose setup protects against a primary service outage, not failure of the entire machine or its network. If no snapshot is available, the backup still displays the notice but level requests return 503. Last snapshot may be stale until the primary returns.

## Android hosting

See [Android server host](android/README.md) for rootless Termux hosting with the existing game server, Playit agent and normal authentication files.

## Scheduled 3.0.0 rollout (December 21, 2026)

Deploy this server revision before 08:00 Europe/Berlin time (07:00 UTC). A background worker persists the minimum compiled build 500 on/after that time, but only once the public stable manifest confirms the planned release `draft-main-569` (3.0.0 build 500). It retries every 30 seconds if publication is delayed. It leaves an already higher minimum unchanged, audits the change, and records the rollout as applied so that later dashboard changes are respected. Older server revisions must be updated/restarted; a GitHub commit alone cannot change a running server's SQLite database. Normal local/offline gameplay remains available.


## Private local guest server (3.0.1+)

Run a separate server on the same PC:

```sh
python3 server/game_server.py --local-mode --host 127.0.0.1 --port 8080
```

For phones or other devices on your trusted LAN, replace `127.0.0.1` with the
host's actual private IPv4 address (for example `192.168.1.50`). Permit TCP
port 8080 on the private network firewall only. In the Full game go to
General Settings → Level Server → Edit Local Server Address, then Use Local
Server (Guest). No public account is sent or required. Browse/Play/Save levels
from the local catalog and upload verified local levels. Guest uploads are
append-only, duplicate-content retries are idempotent, and creator voting,
account management and moderator/server-update actions are unavailable in
guest mode. Operators can manage the local database with the existing local
admin dashboard. Return to Public Server to restore the previous public
connection and account; game update channels are unchanged.

The local server defaults to `server/data/local.sqlite3`, distinct from the
public database. If running both servers on one machine, use different game
and dashboard ports (for example `--port 8082 --admin-port 8083`). The existing
100-level owner limit applies to the shared local guest owner. It accepts loopback and RFC1918 IPv4 addresses only; do not
forward its port, use a tunnel, or expose it through a public reverse proxy.
The local guest mode is deliberately not a replacement for the authenticated
public server. The scheduled public minimum-build promotion does not run in
local mode.


### In-game hosting

3.0.1 also supports a native integrated guest server (General Settings →
Level Server → Use Integrated Server). No external process, Python interpreter,
SQLite installation, or login is needed. It stores levels under the game
save root in `integrated-level-server/levels`. The built-in catalog is
available on the hosting device even when offline. For optional sharing,
choose Share on LAN / Set Host Address and enter the hosting device's private
IPv4 address and TCP port; other game clients choose Join LAN Server. The
host stays running while the game is open. Switch server modes or Stop LAN
Sharing to close the listener. Only share on trusted private networks.
The standalone Python server remains an alternative for an always-on server.
