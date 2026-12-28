#!/bin/bash
# Usage: ./scripts/retry.sh COMMAND [ARGS...]
for n in 1 2; do
  "$@" && exit 0
  echo "::warning::Attempt $n of 3 failed: $*. Retrying in 60 s."
  sleep 60
done
"$@" || { rc=$?; echo "::error::All 3 attempts failed: $*"; exit "$rc"; }
