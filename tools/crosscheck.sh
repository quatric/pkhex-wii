#!/bin/sh
# Checks the save code against PKHeX itself: PKHeX makes a save, pkhex-wii reads it, edits it and writes it, and
# PKHeX must read the result the same way and call its checksums valid.
#   tools/crosscheck.sh /path/to/PKHeX-checkout          needs the .NET SDK and a C compiler
set -e
SRC=${1:?usage: crosscheck.sh /path/to/PKHeX}
W=${WORK:-$(mktemp -d)}
HERE=$(cd "$(dirname "$0")/.." && pwd)
( cd "$SRC/PKHeX.Core" && dotnet build -c Release -o "$W/core" >/dev/null )
export PKHEX_CORE="$W/core/PKHeX.Core.dll"
( cd "$HERE/tools/crosscheck" && dotnet build -c Release -o "$W/cc" >/dev/null )
cc -Wall -I"$HERE/source" "$HERE"/tests/svtool.c "$HERE"/source/pk.c "$HERE"/source/save.c "$HERE"/source/sha1.c "$HERE"/source/data_*.c -o "$W/svtool"
cc -Wall -I"$HERE/source" "$HERE"/tests/host_test.c "$HERE"/source/pk.c "$HERE"/source/save.c "$HERE"/source/sha1.c "$HERE"/source/data_*.c -o "$W/host_test"
CC="dotnet $W/cc/crosscheck.dll"
$CC mons "$W/mons.txt"
"$W/host_test" "$W/mons.txt"
fail=0
for g in colo xd box br ranch; do
    $CC make $g "$W/$g.a"
    $CC info $g "$W/$g.a" > "$W/$g.a.pkhex"
    "$W/svtool" info "$W/$g.a" > "$W/$g.a.c"
    if diff "$W/$g.a.pkhex" "$W/$g.a.c" >/dev/null; then echo "$g: PKHeX's save reads the same here"; else echo "$g: READ DIFFERS"; diff "$W/$g.a.pkhex" "$W/$g.a.c" | head; fail=1; fi
    "$W/svtool" edit "$W/$g.a" "$W/$g.b"
    $CC info $g "$W/$g.b" > "$W/$g.b.pkhex"
    "$W/svtool" info "$W/$g.b" > "$W/$g.b.c"
    if diff "$W/$g.b.pkhex" "$W/$g.b.c" >/dev/null && grep -q 'checksums=valid' "$W/$g.b.pkhex"; then echo "$g: PKHeX reads the edited save the same, checksums valid"; else echo "$g: EDITED SAVE DIFFERS"; diff "$W/$g.b.pkhex" "$W/$g.b.c" | head; grep checksums "$W/$g.b.pkhex"; fail=1; fi
done
exit $fail
