#!/usr/bin/env bash
# test-pack-source.sh: right and wrong release/pack-source.txt files through tools/pack/pack-source.cmake, and the program's marker. Needs cmake and cc
set -u
R=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
export LC_ALL=C
# t runs at the end of a pipe, in a shell of its own: so the counts are lines in two files (macOS has bash 3.2, without lastpipe)
: > "$T/n"; : > "$T/bad"; one() { echo >> "$T/n"; }; fail() { echo >> "$T/bad"; echo "FAILED: $1"; }
CMAKE=${CMAKE:-$(test -x "$R/.venv/bin/cmake" && echo "$R/.venv/bin/cmake" || echo cmake)}; CC=${CC:-cc}
mkdir -p "$T/root/release" "$T/root/src/host"; cp "$R/src/host/ffd_packsrc.h.in" "$T/root/src/host/"
printf 'include("%s/tools/pack/pack-source.cmake")\nmacro(set_property)\nendmacro()\nffd_pack_source("%s" "%s")\n' "$R" "$T/root" "$T/cfg" > "$T/t.cmake"
D='https://drive.usercontent.google.com/download?id=1AbC_d-9&export=download&confirm=t'; P='https://www.mediafire.com/file/a1b2c3/pixel-pack.zip/file'; Z=39593399
A=$(printf 'a%.0s' $(seq 64)); B=$(printf '0%.0s' $(seq 64))
F() { printf 'drive=%s\npage=%s\nsize=%s\nsha256=%s\nlist=%s\n' "$1" "$2" "$3" "$4" "$5"; }
# t NAME on|off|stop : the file is on stdin
t() { rm -rf "$T/cfg"; cat > "$T/root/release/pack-source.txt"; one; local got=stop
    if "$CMAKE" -P "$T/t.cmake" > "$T/out" 2>&1; then grep -q 'FFD_PACK_ON 1' "$T/cfg/ffd_packsrc.h" && got=on || got=off; fi
    [ $got = "$2" ] || fail "$1: $got, expected $2"; }
F "" "" "" "" "" | t empty off
F "$D" "$P" $Z "$A" "$B" | t filled on
cp "$T/cfg/ffd_packsrc.h" "$T/on.h"
F "$D" "https://www.mediafire.com/file/a1b2c3d4e5f6g7h/FFLegends_assets-Complete_2026_12_22.zip/file" $Z "$A" "$B" | t "the name of the pack of 12-22" on
F "$D" "$P" $Z "$A" "" | t "no list" stop; F "" "$P" $Z "$A" "$B" | t "no drive" stop; F "$D" "" $Z "$A" "$B" | t "no page" stop; F "$D" "$P" "" "$A" "$B" | t "no size" stop; F "$D" "$P" $Z "" "$B" | t "no sha256" stop
F "$D" "$P" $Z "$A" "$B" | awk '{ printf "%s\r\n", $0 }' | t CRLF stop; { printf '\357\273\277'; F "" "" "" "" ""; } | t "a BOM" stop; F "" "" "" "" "" | iconv -t UTF-16 | t UTF-16 stop
{ F "" "" "" "" ""; echo; } | t "a line too many" stop; printf '%s' "$(F "$D" "$P" $Z "$A" "$B")" | t "no last line end" stop; F "$D" "$P" $Z "$A" "$B" | sort | t "another order" stop; printf '' | t "nothing in it" stop
F " $D" "$P" $Z "$A" "$B" | t "a space first" stop; F "$D " "$P" $Z "$A" "$B" | t "a space last" stop; F "$D" "$P" $Z "$A	" "$B" | t "a tab" stop
Q='"bC'
for d in 'https://drive.google.com/file/d/1AbC/view?usp=sharing' 'https://drive.usercontent.google.com/download?id=1AbC&export=download' "http${D#https}" "${D/google.com/google.com.evil.example}" "$D&x=1" "${D/1AbC/1A$Q}" "${D/1AbC/1A;bC}" "${D/1AbC/}x/../"; do F "$d" "$P" $Z "$A" "$B" | t "drive=$d" stop; done
for p in 'https://mediafire.com/file/x' 'http://www.mediafire.com/file/x' 'https://www.mediafire.com.evil.example/x' 'https://www.mediafire.com/' 'https://www.mediafire.com/a"b' 'https://www.mediafire.com/a?b=c' 'https://www.mediafire.com/../x' 'https://www.mediafire.com/a b'; do F "$D" "$p" $Z "$A" "$B" | t "page=$p" stop; done
for z in 0 999999 200000001 -5 41MB 39,593,399 039593399 99999999999999999999; do F "$D" "$P" "$z" "$A" "$B" | t "size=$z" stop; done
F "$D" "$P" $Z "$(echo "$A" | tr a-f A-F)" "$B" | t "large hex digits" stop; F "$D" "$P" $Z "${A}a" "$B" | t "65 digits" stop; F "$D" "$P" $Z "${A%a}" "$B" | t "63 digits" stop; F "$D" "$P" $Z "${A%a}g" "$B" | t "no hex digit" stop
rm "$T/root/release/pack-source.txt"; one; "$CMAKE" -P "$T/t.cmake" > /dev/null 2>&1 && fail "no file at all"
# the four builds: address or not, test hooks or not; with this system's own network part
SYS=net_curl.c USES='libcurl|curl_easy|drive\.google\.com' ARC=; [ "$(uname)" = Darwin ] && SYS=net_mac.m USES='NSURLSession|drive\.google\.com' ARC=-fobjc-arc
for on in 0 1; do for h in 0 1; do
    one; rm -rf "$T/cfg"; mkdir -p "$T/cfg"; echo "#define FFD_TEST_HOOKS $h" > "$T/cfg/ffd_testhooks.h"
    if [ $on = 1 ]; then cp "$T/on.h" "$T/cfg/ffd_packsrc.h"; else printf '#define FFD_PACK_ON 0\n#define FFD_PACK_SIZE 0\n#define FFD_PACK_DRIVE ""\n#define FFD_PACK_PAGE ""\n#define FFD_PACK_SHA256 ""\n#define FFD_PACK_LIST ""\n' > "$T/cfg/ffd_packsrc.h"; fi
    ok=1; for c in packsrc.c packdl.c net_get.c net_fetch.c $SYS; do "$CC" -std=gnu11 -O1 $ARC -I"$T/cfg" -I"$R/src/runtime" -c "$R/src/host/$c" -o "$T/$c.o" || ok=0; done
    cat "$T"/{packsrc.c,packdl.c,net_get.c,net_fetch.c,$SYS}.o > "$T/all"
    w=$([ $on = 1 ] && echo "pack-download: on $Z $A" || echo "pack-download: off"); grep -aqF "$w" "$T/all" || ok=0
    net=0; grep -aqE "$USES" "$T/all" && net=1; [ $net = $((on | h)) ] || ok=0
    [ $ok = 1 ] || fail "address $on, test hooks $h (network code $net)"
done; done
n=$(grep -c '' "$T/n"); bad=$(grep -c '' "$T/bad"); echo "$n cases, $bad failed"; [ "$bad" = 0 ]
