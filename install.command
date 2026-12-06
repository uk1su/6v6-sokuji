#!/bin/bash
set -euo pipefail
MK_SOURCE_DIR="$(cd "$(dirname "$0")" && pwd)"
exec bash "$MK_SOURCE_DIR/install.sh"
