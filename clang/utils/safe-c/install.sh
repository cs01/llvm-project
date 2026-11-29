#!/bin/sh
# Install the prebuilt Safe C compiler:
#   curl -fsSL https://raw.githubusercontent.com/safe-c-project/safe-c/main/clang/utils/safe-c/install.sh | sh
# Unpacks the newest safe-c-v* release into ~/.safe-c and links safecc into
# ~/.local/bin. SAFEC_VERSION=safe-c-vX.Y.Z picks a release; SAFEC_HOME and
# SAFEC_BIN change where it goes.
set -eu
repo=safe-c-project/safe-c
home=${SAFEC_HOME:-$HOME/.safe-c}
bindir=${SAFEC_BIN:-$HOME/.local/bin}

case "$(uname -s)-$(uname -m)" in
  Darwin-arm64) plat=macos-arm64 ;;
  Linux-x86_64) plat=linux-x86_64 ;;
  *) echo "safe-c: no prebuilt compiler for $(uname -s) $(uname -m); build it: safe-c-docs/building.md" >&2; exit 1 ;;
esac

# The fork's releases include other projects' tags; take the newest safe-c one
# that has this platform's package (the API lists newest first; a new tag has
# none for the hour CI takes to build them).
version=${SAFEC_VERSION:-$(curl -fsSL "https://api.github.com/repos/$repo/releases?per_page=100" |
  grep -o "/releases/download/safe-c-v[^/\"]*/safe-c-$plat\\.tar\\.gz" | head -1 |
  sed 's|/releases/download/\([^/]*\)/.*|\1|')}
[ -n "$version" ] || { echo "safe-c: found no safe-c release on github.com/$repo" >&2; exit 1; }

# The install below replaces $home whole, so only ever an earlier install
# (every package has bin/clang-safe-c), never what a mistyped SAFEC_HOME names.
if [ -e "$home" ] && [ ! -e "$home/bin/clang-safe-c" ]; then
  echo "safe-c: $home exists and is not a Safe C install; remove it or set SAFEC_HOME" >&2
  exit 1
fi

url=https://github.com/$repo/releases/download/$version/safe-c-$plat.tar.gz
echo "safe-c: installing $version ($plat) into $home"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
curl -fL --progress-bar "$url" -o "$tmp/pkg.tar.gz"
tar xzf "$tmp/pkg.tar.gz" -C "$tmp"
# Replace the whole directory: files from an older release never linger.
rm -rf "$home"
mkdir -p "$(dirname "$home")"
mv "$tmp/safe-c-$plat" "$home"
mkdir -p "$bindir"
ln -sf "$home/bin/safecc" "$bindir/safecc"

echo "safe-c: installed $("$home/bin/clang" --version | head -1)"
case ":$PATH:" in
  *":$bindir:"*) echo "safe-c: try it: safecc hello.c" ;;
  *) echo "safe-c: add $bindir to PATH, then: safecc hello.c" ;;
esac
