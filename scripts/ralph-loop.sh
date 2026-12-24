#!/bin/bash
# The loop inside the runner's tmux session: queued owner tasks first, then spec iterations (capped),
# then idle until a new task arrives. Started by ralph-limited.sh from a temporary copy, so that
# editing this file does not change a running loop.
SPEC_FILE="$1"
WORK_DIR="$2"
BACKEND="$3"
EXTRA_FLAGS="$4"
MAX_ITERATIONS=5
QUEUE="${RALPH_QUEUE:?path of ralph.py}"

q() { python "$QUEUE" "$@"; }

check_status() {
    head -50 "$SPEC_FILE" | sed -n '/^---$/,/^---$/p' | grep -qiE 'status:.*(open|active)'
}

# run_agent <system prompt> <prompt file> [time limit in seconds, 0 = none]
run_agent() {
    local bounded=()
    [[ "${3:-0}" != 0 ]] && bounded=(timeout -k 30 "$3")
    if [[ "$BACKEND" == "codex" ]]; then
        "${bounded[@]}" codex exec --dangerously-bypass-approvals-and-sandbox \
            --config "developer_instructions=$1" $EXTRA_FLAGS - < "$2"
    else
        "${bounded[@]}" claude -p --dangerously-skip-permissions $EXTRA_FLAGS --append-system-prompt "$1" < "$2"
    fi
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
touch "$STATE/heartbeat"
( while kill -0 $$ 2>/dev/null; do touch "$STATE/heartbeat"; sleep 5; done ) >/dev/null 2>&1 &
HEARTBEAT=$!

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
kill "$HEARTBEAT" 2>/dev/null
rm -f "$STATE/heartbeat"
exit 0
