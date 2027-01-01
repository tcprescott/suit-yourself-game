#!/bin/bash
# deploy.sh [staging]: puts the relay online, or its staging copy, and asks whether it answers.
# The first time, it also makes up the secret NETWORK_KEY (src/network.ts). Nobody else ever sees or needs it.
set -euo pipefail
cd "$(dirname "$0")"
environment=${1:-}
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
options=()
secrets=$(npx wrangler secret list --env="$environment" --format json)    # fails, and so ends this, when it can't tell
if ! grep -q '"NETWORK_KEY"' <<< "$secrets"; then
    (umask 077; printf '{"NETWORK_KEY":"%s"}\n' "$(openssl rand -hex 32)" > "$work/secrets.json")
    options=(--secrets-file "$work/secrets.json")
fi
export WRANGLER_OUTPUT_FILE_PATH=${WRANGLER_OUTPUT_FILE_PATH:-$work/output}
npx wrangler deploy --env="$environment" "${options[@]}"
node test/smoke.mjs "$WRANGLER_OUTPUT_FILE_PATH"
