#!/usr/bin/env bash
# Build the portable launcher runtime against the game's glibc 2.31 baseline.
# Run in Ubuntu 20.04 with the repository mounted as the working directory.
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get -o Acquire::Retries=3 update
apt-get -o Acquire::Retries=3 install -y --no-install-recommends \
  build-essential binutils curl ca-certificates xz-utils pkg-config \
  libssl-dev libffi-dev zlib1g-dev libbz2-dev liblzma-dev libsqlite3-dev \
  libreadline-dev tk-dev python3-pil xvfb xauth

python_version=3.12.12
archive="/tmp/Python-${python_version}.tar.xz"
prefix=/opt/df-launcher-python
curl --fail --location --retry 3 "https://www.python.org/ftp/python/${python_version}/Python-${python_version}.tar.xz" -o "$archive"
echo "fb85a13414b028c49ba18bbd523c2d055a30b56b18b92ce454ea2c51edc656c4  $archive" | sha256sum --check
tar -xJf "$archive" -C /tmp
(
  cd "/tmp/Python-${python_version}"
  ./configure --prefix="$prefix" --enable-shared --with-ensurepip=install
  make -j"$(nproc)"
  make install
)
export LD_LIBRARY_PATH="$prefix/lib"
python="$prefix/bin/python3.12"
"$python" -c 'import ssl, tkinter; print(ssl.OPENSSL_VERSION, tkinter.TkVersion)'
"$python" -m pip install --no-cache-dir 'pyinstaller==6.11.1'
"$python" -m PyInstaller --clean --noconfirm --onedir --name df-launcher \
  --paths comp --distpath dist/linux-panel --workpath dist/linux-launcher-work \
  --specpath dist launcher-linux/launcher.py

bundle=dist/linux-panel/DorfplatformerLauncher
mv dist/linux-panel/df-launcher "$bundle"
cp launcher-linux/install.sh launcher-linux/uninstall.sh launcher-linux/README.md "$bundle/"
chmod +x "$bundle/install.sh" "$bundle/uninstall.sh"
echo "${LAUNCHER_BUILD_ID:?missing launcher build ID}" > "$bundle/launcher-build.txt"
# Reuse the game's own icon, in a format supported by Linux desktops.
/usr/bin/python3 -c 'from PIL import Image; import sys; Image.open("icon.ico").save(sys.argv[1])' "$bundle/launcher.png"
mv dist/linux-packages "$bundle/packages"
# No build-time library environment is necessary to run the delivered binary.
unset LD_LIBRARY_PATH
"$bundle/df-launcher" --verify-bundle
XDG_DATA_HOME="$(mktemp -d)" xvfb-run -a "$bundle/df-launcher" --smoke-test
tar -I 'gzip -1' -cf dist/df-launcher-linux-x64.tar.gz -C dist/linux-panel DorfplatformerLauncher
