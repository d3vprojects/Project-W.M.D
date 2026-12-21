#!/usr/bin/env bash
set -euo pipefail

export GHIDRA_INSTALL_DIR="${GHIDRA_INSTALL_DIR:-$HOME/tools/ghidra}"
export JAVA_HOME="${JAVA_HOME:-$HOME/tools/jdk-25}"
export PATH="$JAVA_HOME/bin:$HOME/.local/bin:$PATH"

PROJECT_DIR="${PROJECT_DIR:-$HOME/ProjectWMD/re/ghidra}"
mkdir -p "$PROJECT_DIR"

MODE="${1:-headless}"
shift || true

if [[ "$MODE" == "gui" ]]; then
    exec "$HOME/.local/bin/pyghidra-mcp" \
        --gui \
        --transport streamable-http \
        --host 127.0.0.1 \
        --port 8000 \
        --project-path "$PROJECT_DIR" \
        --project-name worms_wmd \
        "$@"
else
    exec "$HOME/.local/bin/pyghidra-mcp" \
        --transport streamable-http \
        --host 127.0.0.1 \
        --port 8000 \
        --project-path "$PROJECT_DIR" \
        --project-name worms_wmd \
        "$@"
fi
