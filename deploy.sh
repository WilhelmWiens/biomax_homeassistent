#!/bin/sh
# Copy the ESPHome configuration to the machine that runs your ESPHome dashboard.
# Nothing on the target is deleted.
#
# Usage: ./deploy.sh [user@host:/path/to/esphome/config]
#        (or set ESPHOME_CONFIG_TARGET)
set -e
target="${1:-$ESPHOME_CONFIG_TARGET}"
[ -n "$target" ] || { echo "usage: $0 user@host:/path/to/esphome/config" >&2; exit 1; }
cd "$(dirname "$0")/esphome"
scp -r biomax-iobox-c3.yaml biomax-iobox-c6.yaml biomax-wifi-wrf01.yaml packages components "$target/"
