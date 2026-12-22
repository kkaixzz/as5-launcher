#!/usr/bin/env bash
# CI build script for AS5 (GitHub Actions, ubuntu-24.04).
set -euo pipefail
cd "$(dirname "$0")/.."

echo "::group::Install build packages"
sudo apt-get update -y
sudo apt-get install -y --no-install-recommends clang lld llvm make curl jq unzip file python3-pil python3-numpy fonts-dejavu-core lua5.4
clang --version
ld.lld --version
echo "::endgroup::"

echo "::group::Host self-checks for the user game library and RAWG layer (tests/)"
# Builds the console-independent library code (validators, duplicate handling,
# per-account files, save/load round trip, JSON reader) and the RAWG layer
# (URLs, key checks, response parsing; no network, no real key) for this PC and
# runs both. Any failed check stops the build before the PKG is made.
mkdir -p build/hosttest
clang++ -std=gnu++17 -O1 -Wall -Wextra -Isrc -o build/hosttest/library_tests \
  tests/library_tests.cpp src/library_core.cpp src/json_mini.cpp
clang++ -std=gnu++17 -O1 -Wall -Wextra -Isrc -o build/hosttest/rawg_tests \
  tests/rawg_tests.cpp src/rawg_core.cpp src/json_mini.cpp
clang++ -std=gnu++17 -O1 -Wall -Wextra -Isrc -o build/hosttest/installed_list_tests \
  tests/installed_list_tests.cpp src/installed_list.cpp src/json_mini.cpp
(cd build/hosttest && ./library_tests && ./rawg_tests)
# The Torbinal autorun script against a fake console, then AS5's reader on its output.
lua5.4 tests/autorun_tests.lua assets/autorun/NGLN00001.lua build/hosttest/autorun_games.json
build/hosttest/installed_list_tests build/hosttest/autorun_games.json assets/autorun/NGLN00001.lua
echo "::endgroup::"

echo "::group::Download OpenOrbis PS4 Toolchain (latest release)"
TCDIR="$HOME/oo-toolchain"
rm -rf "$TCDIR"; mkdir -p "$TCDIR"
API="https://api.github.com/repos/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/latest"
if [ -n "${GH_TOKEN:-}" ]; then
  curl -fsSL -H "Authorization: Bearer $GH_TOKEN" "$API" -o /tmp/oo-release.json
else
  curl -fsSL "$API" -o /tmp/oo-release.json
fi
echo "Release: $(jq -r .tag_name /tmp/oo-release.json)"
jq -r '.assets[] | "  asset: \(.name)  \(.size) bytes"' /tmp/oo-release.json
URL=$(jq -r '[.assets[] | select(.name | test("llvm-18")) | .browser_download_url][0] // empty' /tmp/oo-release.json)
if [ -z "$URL" ]; then URL=$(jq -r '[.assets[] | select(.name | test("linux"; "i")) | .browser_download_url][0] // empty' /tmp/oo-release.json); fi
if [ -z "$URL" ]; then URL=$(jq -r '[.assets[] | select(.name | test("\\.(tar\\.gz|tgz|tar\\.xz|zip)$")) | .browser_download_url][0] // empty' /tmp/oo-release.json); fi
echo "Downloading $URL"
curl -fL --retry 3 "$URL" -o /tmp/oo-toolchain.archive
case "$URL" in
  *.zip) unzip -q /tmp/oo-toolchain.archive -d "$TCDIR" ;;
  *) tar -xf /tmp/oo-toolchain.archive -C "$TCDIR" ;;
esac
CF=$(find "$TCDIR" -type f -path '*/bin/linux/create-fself' | head -n1)
if [ -z "$CF" ]; then echo "create-fself not found in the toolchain archive"; find "$TCDIR" -maxdepth 4 | head -80; exit 1; fi
export OO_PS4_TOOLCHAIN="$(cd "$(dirname "$CF")/../.." && pwd)"
chmod +x "$OO_PS4_TOOLCHAIN"/bin/linux/* || true
echo "OO_PS4_TOOLCHAIN=$OO_PS4_TOOLCHAIN"
ls "$OO_PS4_TOOLCHAIN" "$OO_PS4_TOOLCHAIN/bin/linux"
ls "$OO_PS4_TOOLCHAIN/lib" | tr '\n' ' '; echo
echo "::endgroup::"

echo "::group::Third-party sources, free font and generated artwork"
mkdir -p third_party assets/fonts sce_sys/about sce_module
curl -fsSL --retry 3 https://raw.githubusercontent.com/nothings/stb/master/stb_image.h -o third_party/stb_image.h
curl -fsSL --retry 3 https://raw.githubusercontent.com/nothings/stb/master/stb_truetype.h -o third_party/stb_truetype.h
SQLITE_OK=1
if curl -fsSL --retry 3 https://www.sqlite.org/2024/sqlite-amalgamation-3460100.zip -o /tmp/sqlite.zip; then
  unzip -j -o -q /tmp/sqlite.zip '*/sqlite3.c' '*/sqlite3.h' -d third_party || SQLITE_OK=0
else
  SQLITE_OK=0
fi
[ -f third_party/sqlite3.c ] || SQLITE_OK=0
FONTBASE=https://raw.githubusercontent.com/google/fonts/main/ofl/poppins
curl -fsSL --retry 3 "$FONTBASE/Poppins-Regular.ttf" -o assets/fonts/Regular.ttf || cp /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf assets/fonts/Regular.ttf
curl -fsSL --retry 3 "$FONTBASE/Poppins-SemiBold.ttf" -o assets/fonts/Bold.ttf || cp /usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf assets/fonts/Bold.ttf
curl -fsSL --retry 3 "$FONTBASE/OFL.txt" -o assets/fonts/OFL.txt || true
python3 ci/make_assets.py
# AS5 sounds: committed WAVs are used as they are; any missing file is regenerated
python3 tools/gen_audio.py --check || python3 tools/gen_audio.py
ls -la assets/audio/*/
file sce_sys/icon0.png sce_sys/pic1.png || true
for m in libc.prx libSceFios2.prx; do
  P=$(find "$OO_PS4_TOOLCHAIN" -type f -name "$m" | head -n1 || true)
  if [ -n "$P" ]; then cp "$P" sce_module/; echo "module: $P"; fi
done
R=$(find "$OO_PS4_TOOLCHAIN" -type f -name right.sprx | head -n1 || true)
if [ -n "$R" ]; then cp "$R" sce_sys/about/right.sprx; echo "about: $R"; fi
echo "::endgroup::"

echo "::group::Verify the CA certificates bundled for update downloads"
# src/update_certs.h is compiled into the updater; a single wrong character
# would make the console reject the certificate, so every block is checked.
python3 ci/check_update_certs.py src/update_certs.h
echo "::endgroup::"

echo "::group::OpenSSL 1.1 for PkgTool.Core"
# PkgTool.Core is a .NET app that needs libssl 1.1; ubuntu-24.04 only ships
# OpenSSL 3, so packaging aborts with "No usable version of libssl was found".
# Install the Ubuntu 20.04 (focal) libssl1.1 runtime package next to OpenSSL 3.
if ! ldconfig -p | grep -q 'libssl.so.1.1'; then
  DEB=""
  for BASE in http://security.ubuntu.com/ubuntu/pool/main/o/openssl http://archive.ubuntu.com/ubuntu/pool/main/o/openssl; do
    NAME=$(curl -fsSL "$BASE/" 2>/dev/null | grep -o 'libssl1\.1_1\.1\.1f-1ubuntu2[0-9.]*_amd64\.deb' | sort -uV | tail -n1 || true)
    if [ -n "$NAME" ] && curl -fsSL --retry 3 "$BASE/$NAME" -o /tmp/libssl1.1.deb; then DEB="$BASE/$NAME"; break; fi
  done
  if [ -z "$DEB" ]; then
    DEB=http://archive.ubuntu.com/ubuntu/pool/main/o/openssl/libssl1.1_1.1.1f-1ubuntu2_amd64.deb
    curl -fsSL --retry 3 "$DEB" -o /tmp/libssl1.1.deb
  fi
  echo "libssl1.1 from $DEB"
  sudo dpkg -i /tmp/libssl1.1.deb
fi
ldconfig -p | grep 'libssl.so.1.1' || echo "::warning::libssl1.1 still missing; packaging may fail"
echo "::endgroup::"

echo "::group::Compile and package"
# Never reuse stale eboot, GP4, PKG, or SFO outputs from a previous build.
make clean
export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1
# Every make run is logged; on failure the compiler errors are also posted as
# annotations (ci/annotate_log.py) so they can be read without the full log.
run_make() {
  local log="$1"; shift
  set +e
  make "$@" 2>&1 | tee "$log"
  local rc=${PIPESTATUS[0]}
  set -e
  if [ "$rc" != "0" ]; then python3 ci/annotate_log.py "$log" "make $*" || true; fi
  return "$rc"
}
if [ "$SQLITE_OK" != "1" ]; then
  echo "::error::SQLite amalgamation unavailable; refusing to publish a PKG without app.db support."
  exit 2
fi
if ! run_make /tmp/make-sqlite.log USE_SQLITE=1; then
  echo "::error::SQLite-enabled AS5 build failed; refusing to fall back to a package without app.db support."
  exit 2
fi
echo "Built WITH app.db (SQLite) support"
echo "::endgroup::"

mkdir -p out
PKG=$(ls *.pkg | head -n1)
cp "$PKG" out/
ls -la out

echo "::group::Verify the version inside the PKG"
# AS5_VERSION in the Makefile is the single source; APP_VER is derived from it.
# Read the param.sfo back out of the finished PKG and fail on any mismatch.
AS5_VERSION=$(make -s print-AS5_VERSION)
AS5_APP_VER=$(make -s print-VERSION)
echo "Makefile: AS5_VERSION=$AS5_VERSION  APP_VER/VERSION=$AS5_APP_VER"
python3 ci/verify_pkg.py --sfo sce_sys/param.sfo --pkg "$PKG" --version "$AS5_VERSION" --app-ver "$AS5_APP_VER" \
  --title-id "$(make -s print-TITLE_ID)" --content-id "$(make -s print-CONTENT_ID)"
sha256sum "out/$PKG"
echo "::endgroup::"
