#!/usr/bin/env bash
# plain-toolchain.sh : on a machine with Ubuntu's x86-64-v3 packages (GitHub's ubuntu-26.04), puts the plain ones of the C start files and the static
# C++ library in their place (same version, the archive's amd64 build). They become part of our programs (check-cpu.sh). Needs sudo; does nothing
# where they are plain already
set -euo pipefail
export LC_ALL=C
crt=$(cc -print-file-name=crt1.o)
level() { readelf -n "$1" 2>/dev/null | sed -n 's/.*x86 ISA needed: *//p' | head -1; }
v3lib() { objdump -d "$(c++ -print-file-name=libstdc++.a)" 2>/dev/null | grep -c '%ymm' || true; }
echo "start file: $(level "$crt"); wide instructions in libstdc++.a: $(v3lib)"
case "$(level "$crt")" in ''|x86-64-baseline) [ "$(v3lib)" = 0 ] && [ "${PLAIN_TEST:-0}" = 0 ] && { echo "plain already"; exit 0; };; esac
N=$(cc -dumpversion | cut -d. -f1); D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
mkdir -p "$D/lists/partial" "$D/cache/archives/partial"
mkdir "$D/none"; : > "$D/main.conf"  # apt without the machine's own settings, where the v3 packages are switched on (APT_CONFIG is read first)
printf 'Dir::Etc::Parts "%s/none";\nDir::Etc::Main "%s/main.conf";\nDir::State::Lists "%s/lists";\nDir::Cache "%s/cache";\n' "$D" "$D" "$D" "$D" > "$D/plain.conf"
chmod -R a+rwX "$D"
export APT_CONFIG="$D/plain.conf"
apt-get update -qq
(cd "$D" && for p in libc6-dev "libstdc++-$N-dev" "libgcc-$N-dev"; do apt-get download -qq "$p=$(dpkg-query -W -f '${Version}' "$p" | head -1)"; done)
if ls "$D"/*amd64v3*.deb > /dev/null 2>&1; then echo "apt still gives the v3 packages" >&2; exit 1; fi
for p in "$D"/*.deb; do dpkg -x "$p" "$D/x"; done
[ "$(level "$(find "$D/x" -name crt1.o)")" = x86-64-baseline ] || { echo "the archive's plain crt1.o is not plain" >&2; exit 1; }
[ "${PLAIN_TEST:-0}" = 1 ] && { echo "test: the plain packages are there, nothing installed"; exit 0; }
sudo dpkg -i "$D"/*.deb > /dev/null
echo "now: start file: $(level "$crt"); wide instructions in libstdc++.a: $(v3lib)"
[ "$(level "$crt")" = x86-64-baseline ] && [ "$(v3lib)" = 0 ]
