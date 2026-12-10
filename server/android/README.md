# Android server host

Run the existing Python game server, its local dashboard, Caddy HTTPS reverse proxy and official Playit daemon on Android. This is a Termux command-line program, not a standalone APK. Requires 64-bit ARM or x86_64 Android with current Termux and OCI-capable proot-distro (v4). No root or Docker daemon required. PRoot is a compatibility layer, not a security sandbox.

## Setup

In Termux, clone the branch containing this directory into private HOME, then:

    bash server/android/termux.sh setup
    bash server/android/termux.sh run --local-only

Game API: http://127.0.0.1:8080. Dashboard: http://127.0.0.1:8081. Ctrl+C stops the stack. The supervisor exits if a service fails. A Termux wake lock is held during run. Android can still stop background processes.

## Standard authentication files

    bash server/android/termux.sh paths

Default private storage: ~/.df-android-server/data. It is independent of the repo and Debian rootfs. Before starting, stop the old server and securely copy its standard files here (copy SQLite WAL/SHM if present; never start two instances against the same database):

- game.sqlite3 — accounts, password hashes, sessions, levels, moderator roles.
- admin-key — normal dashboard authentication file.
- project3d-signing.pem — existing maze Ed25519 signing key.
- project3d-signing.sqlite3 — outstanding maze tokens.
- auth/playit.toml — existing official Playit authentication file, unchanged.
- auth/fullchain.pem and auth/privkey.pem — trusted TLS certificate and private key for your public hostname.

Keep secrets in Termux private storage, not shared Android storage or source control. The original server creates the admin and maze keys if absent. For a new Playit agent, claim it using the official client and move its normal TOML file here securely. Stop the old Playit agent before reusing its identity. Review the agent's tunnel mappings before starting; it loads all tunnels assigned to that agent.

## Public mode

Configure the Playit HTTPS tunnel to forward to 127.0.0.1:8443 (TLS pass-through; do not enable PROXY protocol). Playit does not terminate TLS; HTTPS tunnels may require Premium. See https://playit.gg/support/https-tunnel/. Supply a trusted certificate matching the public hostname. Renew it before expiry. This launcher does not provision certificates or modify Playit account settings.

    bash server/android/termux.sh run \
      --public-url https://YOUR-HOSTNAME \
      --tls-cert /opt/df-data/auth/fullchain.pem \
      --tls-key /opt/df-data/auth/privkey.pem

The public API remains on loopback 8080, the HTTPS origin listens on loopback 8443, and the admin dashboard is on loopback 8081. Never create a tunnel to the admin port. Do not publish plain HTTP login endpoints. The same authentication database is used without conversion. Pass --playit-file /opt/df-data/auth/other.toml for a different normal agent file. Files and keys are not printed by the launcher. Back up the entire private data directory securely while stopped.

## Development

From the repository root: python3 -m unittest discover -s server/android -p 'test_*.py'. Android/Playit integration requires a real device and configured tunnel; tests do not require credentials or network access.
