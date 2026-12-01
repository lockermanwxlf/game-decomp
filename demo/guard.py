"""PreToolUse hook for the demo agent (registered in .claude/settings.local.json; acts only on
subagent tool calls, i.e. payloads with an agent_id, and only while data/demo/active exists): the only thing it may run is `demo/q <words>`.

Reads the hook payload on stdin. Any tool other than Bash, or any Bash command that is not
exactly `demo/q` followed by plain words (no quotes, pipes, redirects, $, ;, &, globs, paths
outside the tool), is denied. Every decision is appended to data/demo/guard.log.
"""
import json
import re
import sys
import time
from pathlib import Path

ALLOWED = re.compile(r"(\./)?demo/q( [A-Za-z0-9_.:+-]+)*")
p = json.load(sys.stdin)
AGENT = p.get("agent_id") or p.get("agent_type")
ARMED = (Path(__file__).resolve().parent.parent / "data/demo/active").exists()
if not AGENT or not ARMED:      # main session, or no demo run in progress: no decision, normal permissions
    sys.exit(0)
cmd = p.get("tool_input", {}).get("command", "")
ok = (p.get("tool_name") == "Bash" and ALLOWED.fullmatch(cmd.strip()) is not None) \
    or p.get("tool_name") in ("SubagentHandback",)          # the subagent's report to the main session
with open(Path(__file__).resolve().parent.parent / "data/demo/guard.log", "a") as fh:
    fh.write(json.dumps({"t": time.time(), "tool": p.get("tool_name"), "cmd": cmd, "ok": ok,
                         "agent": AGENT}) + "\n")
if not ok:
    print(json.dumps({"hookSpecificOutput": {"hookEventName": "PreToolUse", "permissionDecision": "deny",
                      "permissionDecisionReason": "Only `demo/q <args>` is allowed (plain words, no shell syntax)."}}))
