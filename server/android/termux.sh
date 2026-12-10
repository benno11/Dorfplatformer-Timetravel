#!/data/data/com.termux/files/usr/bin/bash
set -euo pipefail
umask 077
here="$(cd "$(dirname "$0")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
state="$HOME/.df-android-server"
distro="df-server"
mkdir -p "$state/data"
chmod 700 "$state" "$state/data"
if [[ "$repo" == /storage/* || "$repo" == /sdcard/* ]]; then
    echo "Clone the repository into Termux's private HOME instead." >&2; exit 1
fi
if [[ "$(uname -m)" != aarch64 && "$(uname -m)" != x86_64 ]]; then
    echo "This host setup supports 64-bit ARM and x86_64 devices." >&2; exit 1
fi
guest() {
    proot-distro login "$distro" --bind "$repo:/opt/df-game" --bind "$state/data:/opt/df-data" -- "$@"
}
if [ "$#" -eq 0 ]; then set -- help; fi
case "$1" in
  setup)
    pkg install -y proot-distro
    if ! proot-distro login "$distro" -- /bin/true; then
        proot-distro install debian:trixie --name "$distro"
    fi
    guest /bin/bash /opt/df-game/server/android/setup-debian.sh
    ;;
  run)
    shift
    command -v termux-wake-lock >/dev/null && termux-wake-lock || true
    trap 'command -v termux-wake-unlock >/dev/null && termux-wake-unlock || true' EXIT
    guest /opt/df-venv/bin/python /opt/df-game/server/android/host.py --data /opt/df-data "$@"
    ;;
  shell)
    guest /bin/bash
    ;;
  paths)
    printf 'Private data: %s\nPlayit file: %s/auth/playit.toml\n' "$state/data" "$state/data"
    ;;
  *)
    echo "Usage: bash server/android/termux.sh setup|run|shell|paths"
    echo "Offline: bash server/android/termux.sh run --local-only"
    echo "Public HTTPS: see server/android/README.md"
    ;;
esac
