#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if [ "$#" -eq 0 ]; then
    TARGETS=(iq12 f7 x60)
else
    TARGETS=("$@")
fi

for target in "${TARGETS[@]}"; do
    SCRIPT="$REPO_ROOT/$target/build.sh"
    if [ ! -x "$SCRIPT" ]; then
        echo "Unknown or non-executable build target: $target ($SCRIPT)" >&2
        exit 1
    fi
    echo ""
    echo "############################################################"
    echo "# Building target: $target"
    echo "############################################################"
    "$SCRIPT"
done

echo ""
echo "=== All requested targets complete ==="
ls -lh "$REPO_ROOT/dist"/*.zip
