#!/bin/bash
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
if [ ! -e /usr/sbin/policy-rc.d ]; then
    printf '#!/bin/sh\nexit 101\n' > /usr/sbin/policy-rc.d
    chmod 755 /usr/sbin/policy-rc.d
fi
apt-get update
apt-get install -y python3 python3-venv ca-certificates curl gnupg caddy
python3 -m venv /opt/df-venv
/opt/df-venv/bin/python -m pip install -r /opt/df-game/server/requirements-maze.txt
curl -fsSL https://packages.playit.gg/keys/playit.gpg | gpg --dearmor --yes -o /usr/share/keyrings/playit.gpg
chmod 644 /usr/share/keyrings/playit.gpg
curl -fsSL -o /etc/apt/sources.list.d/playit.list https://packages.playit.gg/repo-files/playit-debian.list
apt-get update
apt-get install -y playit
if ! command -v playitd >/dev/null && [ ! -x /opt/playit/playitd ]; then
    echo "Playit daemon missing from installed package." >&2; exit 1
fi
mkdir -p /opt/df-data/auth
chmod 700 /opt/df-data /opt/df-data/auth
echo "Setup complete. Import your existing authentication files before starting public mode."
