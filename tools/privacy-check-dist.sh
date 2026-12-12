#!/bin/sh
# Prints CLEAN only if no file in the staged package directory contains the author's real name
# (text or binary, any case). Fail closed.
dir="$1"
[ -d "$dir" ] || { echo "REFUSED: no package dir"; exit 1; }
name="$(powershell -NoProfile -c "[Environment]::GetEnvironmentVariable('JADEGATE_REAL_NAME','User')" | tr -d '\r')"
[ -n "$name" ] || { echo "REFUSED: JADEGATE_REAL_NAME is not set"; exit 1; }
pat="$(printf '%s' "$name" | tr -s ' ' '|')"
grep -r -a -i -l -E "$pat" "$dir"; rc=$?
[ "$rc" -eq 1 ] || { echo "REFUSED: name found in package (rc=$rc)"; exit 1; }
# UTF-16 strings in the DLL (resources, wide literals): dropping the NUL bytes turns them into plain ASCII
list="$(find "$dir" \( -name '*.dll' -o -name '*.exe' \) -print)" || { echo "REFUSED: find failed"; exit 1; }
[ -n "$list" ] || { echo "REFUSED: no DLL in package"; exit 1; }
printf '%s\n' "$list" | while IFS= read -r f; do
  [ -r "$f" ] || { echo "REFUSED: unreadable $f"; exit 1; }
  for w in $(printf '%s' "$name"); do
    # lowercase by hand: grep -i -F aborts on long binary lines in this grep build
    lw="$(printf '%s' "$w" | tr 'A-Z' 'a-z')"
    tr -d '\000' < "$f" | tr 'A-Z' 'a-z' | grep -a -q -F "$lw"; rc=$?
    [ "$rc" -eq 1 ] || { echo "REFUSED: wide string in $f (rc=$rc)"; exit 1; }
  done
done || exit 1
echo CLEAN
