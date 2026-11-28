#!/bin/bash
# usage: run.sh p.c  -> compiles with Safe C; if accepted, runs both and prints classification
export ASAN_OPTIONS=symbolize=0:detect_leaks=0
root=$(cd "$(dirname "$0")/../../../.." && pwd)
f=$1; b=${f%.c}; case $b in /*) ;; *) b=./$b;; esac
. "$root/clang/utils/safe-c/trapped.sh"
SC=${SC:-$root/build.noindex/bin/clang}
SDK=$(xcrun --show-sdk-path 2>/dev/null)
read -ra REF <<< "$(grep -v "^#" "$root/clang/utils/safe-c/ref-flags")"
/usr/bin/clang "${REF[@]}" -include $root/clang/lib/Headers/safec.h -O1 "$f" -o $b.asan 2>$b.asanerr || { echo "ORACLEBUILDFAIL $f: $(head -2 $b.asanerr)"; exit 0; }
if ! $SC -fsafe-c -isysroot $SDK -O1 "$f" -o $b.sc 2>$b.scerr; then
  # Rejected: did the program have a bug ASan sees with this input?
  perl -e 'alarm 10; exec @ARGV' $b.asan >$b.asout 2>&1
  if grep -qE 'ERROR: AddressSanitizer|runtime error' $b.asout; then k=REJECT_BUG; else k=REJECT_CLEAN; fi
  echo "$k $(basename $f): $(grep -m1 error: $b.scerr | sed "s/.*error: //" | cut -c1-90)"; exit 0; fi
perl -e 'alarm 10; exec @ARGV' $b.sc >$b.scout 2>&1; rs=$?
perl -e 'alarm 10; exec @ARGV' $b.asan >$b.asout 2>&1; ra=$?
asanerr=$(grep -m1 -E 'ERROR: AddressSanitizer|runtime error' $b.asout)
if trapped $rs $b.scout; then cls=TRAP; elif [ -n "$asanerr" ]; then cls=HOLE; else cls=OK; fi
echo "$cls $(basename $f) sc=$rs asan=$ra :: $asanerr :: $(head -c 200 $b.scout | tr '\n' ' ')"
