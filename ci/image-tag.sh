#!/bin/sh
# The CI image's tag (ci/Dockerfile): a hash of everything that goes into it,
# so that a change to any of them builds a new image and nothing else does.
set -eu
cd "$(dirname "$0")/.."
{ cat ci/Dockerfile ci/setup-debian.sh; grep '^MINGW_' bench/fetch-testsuites.sh; } | sha256sum | cut -c1-16
