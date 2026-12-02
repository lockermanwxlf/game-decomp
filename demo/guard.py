"""PreToolUse hook that restricts subagents during a demo or H3 run.

Registered in .claude/settings.local.json (copy: demo/hook-settings.json). It acts only on subagent tool
calls (payloads with an agent_id) and only while data/demo/active exists; otherwise it makes no decision
and normal permissions apply. data/demo/active is a JSON object; its "mode" picks the allowed set:

  "demo" (default)  Bash running exactly `demo/q` + plain words (no quotes, pipes, redirects, $, ;, &)
  "h3"              Read of data/h3/batches[-MODEL]/bNN.md, Write of data/h3/out[-MODEL]/bNN/I.c, nothing else

The subagent's final hand-back is always allowed. Every decision is appended to data/demo/guard.log.
"""
import json
import re
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
ACTIVE = REPO / "data/demo/active"
Q_CMD = re.compile(r"(\./)?demo/q( [A-Za-z0-9_.:+-]+)*")
H3_READ = re.compile(re.escape(str(REPO)) + r"/data/h3/batches(-[a-z]+)?/b\d+\.md")
H3_WRITE = re.compile(re.escape(str(REPO)) + r"/data/h3/out(-[a-z]+)?/b\d+/\d+\.c")

p = json.load(sys.stdin)
agent = p.get("agent_id") or p.get("agent_type")
if not agent or not ACTIVE.exists():
    sys.exit(0)
try:
    mode = json.loads(ACTIVE.read_text()).get("mode", "demo")
except ValueError:
    mode = "demo"
tool, inp = p.get("tool_name"), p.get("tool_input", {})
cmd = inp.get("command", "")
path = inp.get("file_path", "")
if tool == "SubagentHandback":                      # the subagent's report to the main session
    ok = True
elif mode == "h3":
    ok = (tool == "Read" and H3_READ.fullmatch(path) is not None) or \
         (tool == "Write" and H3_WRITE.fullmatch(path) is not None)
else:
    ok = tool == "Bash" and Q_CMD.fullmatch(cmd.strip()) is not None
with open(REPO / "data/demo/guard.log", "a") as fh:
    fh.write(json.dumps({"t": time.time(), "mode": mode, "tool": tool, "cmd": cmd or path, "ok": ok,
                         "agent": agent}) + "\n")
if not ok:
    why = ("Only reading your batch file and writing your answer files is allowed." if mode == "h3"
           else "Only `demo/q <args>` is allowed (plain words, no shell syntax).")
    print(json.dumps({"hookSpecificOutput": {"hookEventName": "PreToolUse", "permissionDecision": "deny",
                                             "permissionDecisionReason": why}}))
