#!/bin/sh
# Build the web version and deploy it to Cloudflare (wrangler.jsonc).
#   web/deploy.sh              build, then deploy
#   web/deploy.sh --dry-run    build and check, upload nothing
# Extra arguments go to `wrangler deploy`. Needs Emscripten (EMSDK, default
# ~/emsdk), Node.js (npx) and `npx wrangler login` once.
set -eu
cd "$(dirname "$0")/.."

EMSDK=${EMSDK:-$HOME/emsdk}
if [ ! -f "$EMSDK/emsdk_env.sh" ]; then
    echo "deploy: no Emscripten SDK in $EMSDK (set EMSDK to it)" >&2
    exit 1
fi
export EMSDK
. "$EMSDK/emsdk_env.sh" >/dev/null 2>&1

cmake --preset web
cmake --build --preset web

# The site: the page as index.html, and the data script it loads.
site=build-web/site
rm -rf "$site"
mkdir -p "$site"
cp build-web/frostbop.html "$site/index.html"
cp build-web/frostbop-data.js "$site/"

npx --yes wrangler@4 deploy "$@"
