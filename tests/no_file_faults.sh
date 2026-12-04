#!/usr/bin/env bash
# The plug-in binaries (and fmlume-qa) must not contain the file-writing test hooks: neither the Kit's
# (CHEEBOW_AUDIO_FILE_FAULTS) nor FMLUME's (FMLUME_FILE_FAULTS). CTest fmlume_no_file_faults.
#   - control: the test program that has the hooks shows both markers
#   - each binary contains the Kit's SafeFile (so the search is not looking at the wrong file), but no marker
#   no_file_faults.sh <test program with the hooks> <binary>...
set -uo pipefail
FAULTY="$1"; shift
MARKERS=('.cheebow-file-faults-collision.tmp' 'fmlume-file-faults-built-in')
PRESENT='the temporary file could not be created in'
FAILED=0
has() { LC_ALL=C grep -aqF -- "$2" "$1"; }
for m in "${MARKERS[@]}"; do
    if has "$FAULTY" "$m"; then echo "ok: the test program has the marker $m (control)"; else echo "FAIL: no marker $m in $FAULTY - this check sees nothing"; FAILED=1; fi
done
for binary in "$@"; do
    [ -f "$binary" ] || { echo "FAIL: no binary $binary"; FAILED=1; continue; }
    if ! has "$binary" "$PRESENT"; then echo "FAIL: $(basename "$binary") does not contain the Kit's SafeFile - this check sees nothing"; FAILED=1; continue; fi
    found=0
    for m in "${MARKERS[@]}"; do has "$binary" "$m" && { echo "FAIL: $(basename "$binary") contains the test hooks ($m)"; found=1; }; done
    [ $found -eq 0 ] && echo "ok: $(basename "$binary") has the Kit's SafeFile without test hooks" || FAILED=1
done
exit $FAILED
