#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
# SPDX-FileCopyrightText: 2026 dogkeeper886

# What each tool in mcp/ACTIONS.md must do. Run it with: cicd/on-desktop.sh check-mcp
# The tool acts through kdenlive_mcp, as an agent does. dogtail reads the result from outside, so a tool
# can't pass by saying "done".

import json
import subprocess

from window import clips_in_bin, enabled, expect, start, windows

mcp = subprocess.Popen(["/kdenlive/prefix/bin/kdenlive_mcp"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)


def ask(method, **params):
    mcp.stdin.write(json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": params}) + "\n")
    mcp.stdin.flush()
    return json.loads(mcp.stdout.readline())


def call(tool, **arguments):
    """The text a tool answers with."""
    reply = ask("tools/call", name=tool, arguments=arguments)
    return reply["result"]["content"][0]["text"] if "result" in reply else reply["error"]["message"]


def listed(part):
    """The lines of a snapshot that hold this part, such as 'button "Save"'."""
    return [line.strip() for line in call("snapshot").split("\n") if f"- {part} " in line]


ask("initialize", protocolVersion="2025-11-25", capabilities={}, clientInfo={"name": "check-mcp", "version": "1"})
start("/tmp/test-mix.kdenlive", settings="[misc]\nagentControl=true\n")
expect("the project opens", windows, lambda got: got == ["test-mix / DV/DVD PAL — Kdenlive"], 60)
expect("snapshot lists the 3 clips that the Project Bin shows", lambda: (len(listed('treeitem "Color Clip"')), len(clips_in_bin())), lambda got: got == (3, 3))
expect('snapshot says that "Save" is disabled, as the window does', lambda: (listed('button "Save"'), enabled("Save")),
       lambda got: len(got[0]) == 1 and "[disabled]" in got[0][0] and got[1] == {"Save": False})
