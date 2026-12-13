#!/bin/bash
# SPDX-License-Identifier: CC0-1.0
# SPDX-FileCopyrightText: 2026 dogkeeper886

# A fresh Claude Code session controls the Kdenlive of ~/kdenlive-local, on a private desktop, through the
# "kdenlive" MCP server that is registered in Claude Code. GitHub doesn't run this: it needs a Claude login.
#   cicd/check-agent.sh            let the agent do the job
#   cicd/check-agent.sh no-agent   leave the job undone, to see the check fail
set -eo pipefail
cd "$(dirname "$0")/.."
export KDENLIVE_CI=$HOME/kdenlive-local AGENT_SECONDS=300
run=$KDENLIVE_CI/agent; mkdir -pm 700 "$run"; rm -f "$run"/{kdenlive-agent.sock,done}
answer=$KDENLIVE_CI/logs/agent.jsonl; : >"$answer"
[ "$1" = no-agent ] && AGENT_SECONDS=10

job='Kdenlive is open. Do this with the kdenlive tools, in this order:
1. Click the "Undo" button once, and keep the error it gives.
2. Make a new folder in the Project Bin.
3. Add a color clip. Keep the values the dialog offers.
4. Search for "Folder" in the Project Bin.
5. Select the clip "Second" that starts at frame 536 of the timeline.
6. Look at a picture of the window, and at a picture of the video at frame 950.
End with these three lines:
UNDO: the error
MONITOR: the colour the Project Monitor shows in the picture of the window
FRAME 950: the colour of the video there'

cicd/on-desktop.sh check-agent &
trap 'kill $! 2>/dev/null || true' EXIT
if [ "$1" != no-agent ]; then
  until [ -S "$run/kdenlive-agent.sock" ]; do kill -0 $! && sleep 1; done
  (cd "$run" && XDG_RUNTIME_DIR=$run claude -p "$job" --tools "" --allowedTools "mcp__kdenlive" --no-session-persistence --verbose --output-format stream-json) >"$answer" </dev/null
  touch "$run/done"
fi
wait $!
report=$(jq -r 'select(.type == "result").result' "$answer" | grep -E '^(UNDO|MONITOR|FRAME 950):')
echo "$report"
for line in 'UNDO:.*"Undo" is disabled' 'MONITOR:.*(red|pink|salmon)' 'FRAME 950:.*green'; do
  grep -qiE "$line" <<<"$report" && echo "ok the agent reports $line" || { echo "FAILED the agent reports $line"; exit 1; }
done
