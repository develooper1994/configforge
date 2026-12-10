#!/usr/bin/env bash
# Install required packages on GitHub's Ubuntu 26.04 jobs.
set -eu

if [ "$#" -eq 0 ]; then
    printf '%s\n' "usage: $0 PACKAGE..." >&2
    exit 2
fi
for package in "$@"; do
    case "$package" in
        ''|-*|*[!a-z0-9.+-]*) exit 2 ;;
    esac
done

if sudo apt-get update && sudo apt-get install -y "$@"; then
    exit 0
fi

# A hosted runner can have third-party sources but no usable Ubuntu index.
# Use the same release's signed archive for this invocation only.
. /etc/os-release
key=/usr/share/keyrings/ubuntu-archive-keyring.gpg
if [ "${ID:-}" != ubuntu ] || [ "${VERSION_CODENAME:-}" != resolute ] ||
   [ ! -r "$key" ]; then
    printf '%s\n' 'Ubuntu 26.04 and its archive keyring are required' >&2
    exit 1
fi

printf '%s\n' 'Retrying package setup with the signed Ubuntu archive' >&2
tmp=$(mktemp -d /tmp/cf-ci-apt.XXXXXXXX)
trap 'rm -rf -- "$tmp"' EXIT
chmod 0755 "$tmp"
cat > "$tmp/ubuntu.sources" <<EOF
Types: deb
URIs: https://archive.ubuntu.com/ubuntu/
Suites: resolute resolute-updates
Components: main universe
Signed-By: $key

Types: deb
URIs: https://security.ubuntu.com/ubuntu/
Suites: resolute-security
Components: main universe
Signed-By: $key
EOF
opts=(-o "Dir::Etc::sourcelist=$tmp/ubuntu.sources" -o 'Dir::Etc::sourceparts=-')
sudo apt-get "${opts[@]}" -o APT::Update::Error-Mode=any update
sudo apt-get "${opts[@]}" install -y "$@"
