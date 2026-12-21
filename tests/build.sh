#!/bin/sh
# Build an isolated copy with disposable credentials. Never upload this image.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp -R components energy-pm.yaml MiniPMG3-stock-2.2.0.csv init_secrets.py "$tmp"
cd "$tmp"
python3 init_secrets.py
uv run --with esphome==2026.12.2 esphome config energy-pm.yaml >/dev/null
uv run --with esphome==2026.12.2 esphome compile energy-pm.yaml
