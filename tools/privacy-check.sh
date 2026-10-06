#!/bin/sh
# Prints CLEAN and exits 0 only when neither tracked content nor git metadata contains the
# author's real name. The name is read from the JADEGATE_REAL_NAME user environment variable
# and is never printed. Every error refuses (fail closed).
name="$(powershell -NoProfile -c "[Environment]::GetEnvironmentVariable('JADEGATE_REAL_NAME','User')" | tr -d '\r')"
[ -n "$name" ] || { echo "REFUSED: JADEGATE_REAL_NAME is not set"; exit 1; }
pat="$(printf '%s' "$name" | tr -s ' ' '|')"

git grep --cached -I -i -q -E "$pat"; rc=$?
[ "$rc" -eq 1 ] || { echo "REFUSED: tracked content (rc=$rc)"; exit 1; }

meta="$(git log --all --format='%an %ae %cn %ce %B' 2>/dev/null; git config user.name; git config user.email)"
printf '%s\n' "$meta" | grep -i -q -E "$pat"; rc=$?
[ "$rc" -eq 1 ] || { echo "REFUSED: git metadata (rc=$rc)"; exit 1; }

echo CLEAN
