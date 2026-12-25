#!/bin/bash
# Run a ralph loop on a spec file
# Runs queued owner tasks (ralph task "..."), then up to five spec iterations while the spec status is
# open/active, then waits for tasks. The loop itself is ralph-loop.sh.
# Usage: ralph-limited.sh <spec.md> [--backend claude|codex] [-- extra-flags...]
#
# Supports both Claude Code and Codex backends.
# Default: claude. Set RALPH_BACKEND=codex or pass --backend codex.

set -e

SPEC_FILE="${1:?Usage: ralph-limited.sh <spec.md> [--backend claude|codex] [-- extra-flags...]}"
shift

BACKEND="${RALPH_BACKEND:-claude}"
if [[ "$1" == "--backend" ]]; then
    BACKEND="$2"
    shift 2
fi

EXTRA_FLAGS=""
if [[ "$1" == "--" ]]; then
    shift
    EXTRA_FLAGS="$*"
fi

# Resolve to absolute path
SPEC_FILE="$(cd "$(dirname "$SPEC_FILE")" && pwd)/$(basename "$SPEC_FILE")"

if [[ ! -f "$SPEC_FILE" ]]; then
    echo "Spec file not found: $SPEC_FILE"
    exit 1
fi

SESSION="ralph-$(basename "$SPEC_FILE" .md)"
WORK_DIR="$(pwd)"

# Check if already running
if tmux has-session -t "$SESSION" 2>/dev/null; then
    echo "tmux session already exists: $SESSION (check: ralph status; a dead one: tmux kill-session -t $SESSION)"
    echo "  Attach: tmux attach -t $SESSION"
    exit 0
fi

# Run the loop from a temporary copy (editing ralph-loop.sh must not change a running loop)
SCRIPTS="$(cd "$(dirname "$0")" && pwd -W 2>/dev/null || pwd)"
LOOP_SCRIPT=$(mktemp /tmp/ralph-loop-XXXXXX.sh)
tr -d '\r' < "$SCRIPTS/ralph-loop.sh" > "$LOOP_SCRIPT"
chmod +x "$LOOP_SCRIPT"

echo "Starting ralph on $SPEC_FILE"
echo "  Backend: $BACKEND"
echo "  Work dir: $WORK_DIR"
[[ -n "$EXTRA_FLAGS" ]] && echo "  Flags:    $EXTRA_FLAGS"

# The runner's own check after a task that changed files; passed through MSYS path conversion untouched
if [[ -z "${RALPH_VERIFY+set}" && -f "$WORK_DIR/scripts/test.sh" ]]; then
    RALPH_VERIFY="./scripts/test.sh --build-dir build-task --no-smoke"
fi

# Launch tmux with a login shell running the loop script
tmux new-session -d -s "$SESSION" -c "$WORK_DIR" \
    env RALPH_QUEUE="$SCRIPTS/ralph.py" ${RALPH_HOME:+RALPH_HOME="$RALPH_HOME"} \
    RALPH_VERIFY="$RALPH_VERIFY" MSYS2_ENV_CONV_EXCL=RALPH_VERIFY \
    RALPH_SPEC_ITERATIONS="${RALPH_SPEC_ITERATIONS:-5}" \
    RALPH_CLAUDE="${RALPH_CLAUDE:-claude}" \
    bash -l -c 'bash "$@"; exec bash -l' ralph "$LOOP_SCRIPT" "$SPEC_FILE" "$WORK_DIR" "$BACKEND" "$EXTRA_FLAGS"

echo "  Session:  $SESSION"
echo "  Attach:   tmux attach -t $SESSION"
