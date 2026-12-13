#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
# SPDX-FileCopyrightText: 2026 dogkeeper886

# What each tool in mcp/ACTIONS.md must do. Run it with: cicd/on-desktop.sh check-mcp
# The tool acts through kdenlive_mcp, as an agent does. dogtail reads the result from outside, so a tool
# can't pass by saying "done".

import json
import re
import subprocess

from window import around, clips_in_bin, enabled, expect, nameless, parts, press, start, windows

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
    """Where a snapshot lists this part, such as 'button "Save"': for each, the lines from the window down to it."""
    found, path = [], []
    for line in call("snapshot").split("\n")[1:]:
        depth = (len(line) - len(line.lstrip())) // 2
        path[depth:] = [line.strip()[2:]]
        if path[-1].startswith(part + " "):
            found.append(list(path))
    return found


def named(parts):
    """The names of these snapshot lines, from the inside out."""
    return [re.search(r'^\w+ "(.*?)"( \[|$)', part).group(1) for part in reversed(parts)]


ask("initialize", protocolVersion="2025-11-25", capabilities={}, clientInfo={"name": "check-mcp", "version": "1"})
start("/tmp/test-mix.kdenlive", settings="[misc]\nagentControl=true\n")
expect("the project opens", windows, lambda got: got == ["test-mix / DV/DVD PAL — Kdenlive"], 60)
expect("snapshot lists the 3 clips that the Project Bin shows", lambda: (len(listed('treeitem "Color Clip"')), len(clips_in_bin())), lambda got: got == (3, 3))
expect('snapshot says that "Save" is disabled, as the window does', lambda: (listed('button "Save"'), enabled("Save")),
       lambda got: len(got[0]) == 1 and "[disabled]" in got[0][0][-1] and got[1] == {"Save": False})

expect('each "Rewind" says which monitor it belongs to', lambda: [[named(path[:-1]) for path in listed('button "Rewind"')], [around(n) for n in parts("push button", "Rewind")]],
       lambda got: all(len(rewinds) == 2 and "Clip Monitor" in rewinds[0] and "Project Monitor" in rewinds[1] for rewinds in got))
for tab in [n.name for n in parts("page tab") if n.showing]:
    press("page tab", tab)
    expect(f'with "{tab}" open, every button and field has a name', nameless, lambda got: got == [])
