#!/bin/bash
# The loop inside the runner's tmux session: queued owner tasks first, then spec iterations (capped),
# then idle until a new task arrives. Started by ralph-limited.sh from a temporary copy, so that
# editing this file does not change a running loop.
SPEC_FILE="$1"
WORK_DIR="$2"
BACKEND="$3"
EXTRA_FLAGS="$4"
MAX_ITERATIONS="${RALPH_SPEC_ITERATIONS:-5}"
QUEUE="${RALPH_QUEUE:?path of ralph.py}"
# MSYS2's Python: the job objects do not hold for the Microsoft Store one that "python" can resolve to
PYTHON="${RALPH_PYTHON:-/ucrt64/bin/python}"
q() { "$PYTHON" "$QUEUE" "$@"; }

# "--agent <backend> <flags> <system prompt file> <prompt file>": one agent run, started inside its own job
if [[ "$1" == "--agent" ]]; then
    unset RALPH_RUNNER
    if [[ "$2" == "codex" ]]; then
        exec codex exec --dangerously-bypass-approvals-and-sandbox \
            --config "developer_instructions=$(cat "$4")" $3 - < "$5"
    fi
    exec "${RALPH_CLAUDE:-claude}" -p --dangerously-skip-permissions $3 --append-system-prompt "$(cat "$4")" < "$5"
fi

[[ -x "$PYTHON" || -x "$PYTHON.exe" ]] || { echo "ralph: no MSYS2 python at $PYTHON (pacman -S mingw-w64-ucrt-x86_64-python)"; exit 1; }

# Become the queue's only runner: the guard holds an OS lock and takes every child with it when it dies
export RALPH_BASH="$(/usr/bin/cygpath -w "$BASH")"
if [[ -z "$RALPH_RUNNER" ]]; then
    exec "$PYTHON" "$QUEUE" guard --runner -- "$RALPH_BASH" "$0" "$@"
fi


check_status() {
    head -50 "$SPEC_FILE" | sed -n '/^---$/,/^---$/p' | grep -qiE 'status:.*(open|active)'
}

# run_agent <system prompt> <prompt file> [time limit in seconds, 0 = none]
run_agent() {
    local system code
    system=$(mktemp /tmp/ralph-system-XXXXXX.txt)
    printf '%s\n' "$1" > "$system"
    q guard --timeout "${3:-0}" -- "$RALPH_BASH" "$0" --agent "$BACKEND" "$EXTRA_FLAGS" "$system" "$2"
    code=$?
    rm -f "$system"
    return $code
}

banner() {
    echo ""
    echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
    echo "$1 — $(date '+%H:%M:%S')"
    echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
}

cd "$WORK_DIR" || exit 1
q recover || exit 1
STATE="$(dirname "$QUEUE")/.."
[[ -f "$STATE/.git" ]] && STATE="$(sed -n 's/^gitdir: //p' "$STATE/.git" | tr -d '\r')/../../.."
STATE="${RALPH_HOME:-$STATE/.ralph}"
mkdir -p "$STATE"
activity() { echo "$1" > "$STATE/activity"; }
activity "start"

iteration=0
idle=0
while true; do
    cd "$WORK_DIR"
    id="$(q next | tr -d '\r'; exit "${PIPESTATUS[0]}")"
    code=$?
    if [[ $code -eq 0 && -n "$id" ]]; then
        idle=0
        banner "Ralph zadanie $id"
        activity "zadanie $id"
        SYSTEM="Ralph owner task $id. Spec (constraints apply, its desired state is not the task): $SPEC_FILE

$(cat "$SPEC_FILE")"
        run_agent "$SYSTEM" "$STATE/tasks/$id.prompt.md" "${RALPH_TASK_TIMEOUT:-7200}"
        q finish "$id" --exit $?
    elif check_status && [[ $iteration -lt $MAX_ITERATIONS ]]; then
        idle=0
        iteration=$((iteration + 1))
        banner "Ralph iteration $iteration"
        activity "iteracja specyfikacji $iteration/$MAX_ITERATIONS"
        PROMPT_FILE=$(mktemp /tmp/ralph-prompt-XXXXXX.txt)
        echo "You are inside a Ralph loop — a meditative iteration toward a desired state. Activate the ralph-loops skill and follow its instructions for iterating on the spec above." > "$PROMPT_FILE"
        run_agent "Ralph iteration $iteration. Spec: $SPEC_FILE

$(cat "$SPEC_FILE")" "$PROMPT_FILE"
        rm -f "$PROMPT_FILE"
        echo "--- Iteration complete ---"
    else
        [[ -n "$RALPH_EXIT_WHEN_IDLE" ]] && break
        if [[ $idle -eq 0 ]]; then
            banner "Ralph czeka na zadania (ralph task \"...\")"
            activity "czeka na zadania"
            idle=1
        fi
        sleep "${RALPH_POLL:-5}"
        continue
    fi
    sleep "${RALPH_PAUSE_BETWEEN:-2}"
done
exit 0
