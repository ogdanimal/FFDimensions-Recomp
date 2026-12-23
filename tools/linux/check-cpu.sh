#!/usr/bin/env bash
# check-cpu.sh FILE... : a Linux program or library of ours must run on every x86-64 processor. Fails when a file
#   - says it needs more (the ELF note "x86 ISA needed": the system then refuses to start it), or
#   - holds instructions of newer processors outside the functions that check the processor themselves (SDL's, their names end in the level: ..._AVX2).
# Why (12-23): GitHub's ubuntu-26.04 uses Ubuntu's packages for x86-64-v3 (gcc's default level, crt1.o, libstdc++.a). Every release from v0.5.0 to
# v0.8.0 refused to start without AVX2, and 1.1.3's fused multiply-adds gave 273 pixel art pictures other shades. Before stripping: the names count
set -euo pipefail
export LC_ALL=C
[ $# -gt 0 ] || { echo "usage: check-cpu.sh FILE..." >&2; exit 2; }
bad=0
for f in "$@"; do
    [ -s "$f" ] || { echo "check-cpu: no $f" >&2; exit 2; }
    note=$(readelf -n "$f" 2>/dev/null | sed -n 's/.*x86 ISA needed: *//p' | head -1)
    case "$note" in ''|x86-64-baseline) ;; *) echo "check-cpu: $(basename "$f") needs $note: it does not start on older processors" >&2; bad=1;; esac
    named=$(nm "$f" 2>/dev/null | grep -c ' [tT] ' || true)
    found=$(objdump -d --no-show-raw-insn "$f" | awk '
        /^[0-9a-f]+ <.*>:$/ { fn = $2; gsub(/[<>:]/, "", fn); next }
        $2 ~ /^v/ && $2 !~ /^(verr|verw|vm[a-z]+)$/ || $2 ~ /^(andn|bzhi|shlx|shrx|sarx|rorx|mulx|pdep|pext|blsr|blsi|blsmsk|bextr|movbe|lzcnt)[lqw]?$/ ||
        $2 ~ /^(popcnt|pshufb|palignr|ptest|pmulld|pminsd|pmaxsd|roundss|roundsd|roundps|roundpd|pblendw|blendv|dpps|insertps|pinsrd|pinsrq|pextrd|pextrq|pmovzx|pmovsx|crc32|pcmpgtq|pcmpeqq|packusdw|haddps|pabs|pcmpistri)/ {
            if (fn !~ /_?(SSE3|SSSE3|SSE41|SSE42|AVX|AVX2|AVX512F)$/) n[fn]++ }
        END { for (k in n) print n[k], k }' | sort -rn)
    if [ -n "$found" ]; then
        if [ "$named" = 0 ] && [ "$note" = x86-64-baseline ]; then
            echo "check-cpu: $(basename "$f"): a stripped program: only its note was checked"  # (its functions were, by package.sh)
        else
            echo "check-cpu: $(basename "$f") holds instructions of newer processors in $(wc -l <<< "$found") function(s):" >&2
            sed -n '1,8p' <<< "$found" >&2; bad=1
        fi
    fi
done
[ $bad = 0 ] && echo "check-cpu: every x86-64 processor"
exit $bad
