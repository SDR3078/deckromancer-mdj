#!/usr/bin/env bash
# manifest.sh — one sha256 over the whole tree, computed exactly as verify.sh's tree_sums: every path with its type and
# mode, then every file's sha256; logs/ and ./.git (a directory or a worktree's file) excluded. Equal before and after a release run = the run left the tree
# alone, and the log in logs/ describes exactly this tree.
#   release/manifest.sh [ROOT]        (ROOT defaults to this project)
set -u
ROOT="$(cd "${1:-$(dirname "$0")/..}" 2>/dev/null && pwd)" || { echo "manifest.sh: no such directory: ${1:-}" >&2; exit 1; }
[ -f "$ROOT/verify.sh" ] || { echo "manifest.sh: $ROOT is not the project (no verify.sh)" >&2; exit 1; }
tree_sums(){ (cd "$ROOT" && find . -path ./.git -prune -o -not -path './logs/*' -printf '%y %m %p -> %l\n' | LC_ALL=C sort &&
              find . -path ./.git -prune -o -type f -not -path './logs/*' -print0 | LC_ALL=C sort -z | xargs -0 sha256sum); }
tree_sums | sha256sum | cut -c1-64
