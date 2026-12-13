#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
# SPDX-FileCopyrightText: 2026 dogkeeper886

# What each tool in mcp/ACTIONS.md must do. Run it with: cicd/on-desktop.sh check-mcp
# The tool acts through kdenlive_mcp, as an agent does. dogtail reads the result from outside, so a tool
# can't pass by saying "done".

import json
import re
import subprocess

from window import around, clips_in_bin, enabled, expect, field, in_bin, nameless, parts, press, start, whole_window, windows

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


def use(tool, part, **arguments):
    """Call a tool on this part by its number in a new snapshot, and return the answer."""
    expect(f"snapshot lists {part}", lambda: listed(part) or call("snapshot"), lambda got: isinstance(got, list))
    return call(tool, ref=re.search(r"\[ref=(e\d+)\]", listed(part)[0][-1]).group(1), **arguments)


def click(part):
    return use("click", part)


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
    expect("snapshot gives each of them a name", lambda: re.findall(rf"- (?:button|buttonmenu|checkbox|radiobutton|combobox|spinbox|slider|editabletext)(?: \"\W*\")? \[.*", call("snapshot")), lambda got: got == [])

before = whole_window()
answer = click('button "Undo"')
expect('click on the disabled "Undo" is refused with a clear error', lambda: answer, lambda got: got == 'status: failed\nerror: button "Undo" is disabled.')
expect("the refused click changed nothing", whole_window, lambda got: got == before)
click('pagetab "Project Bin"')
expect('click on the tab "Project Bin" opens it', in_bin, lambda got: len(got) == 4)
answer = click('button "Create Folder"')
expect('click on "Create Folder" makes a folder in the Project Bin', in_bin, lambda got: "Folder" in got)
expect("the answer says what changed", lambda: answer, lambda got: got.startswith("status: completed\n") and '+ treeitem "Folder"' in got)

main = windows()[0]
answer = call("handle_dialog", button="OK")
expect("handle_dialog without a dialog is refused", lambda: answer, lambda got: got == "status: failed\nerror: No dialog is open.")
for menu in "Media", "Add Media":
    click(f'menuitem "{menu}"')
answer = click('menuitem "Add Color Clip…"')
expect("the dialog is open", windows, lambda got: "Color Clip Dialog" in got)
expect("the answer tells about the dialog and its buttons", lambda: answer.split("dialog:")[1].split("messages:")[0],
       lambda got: '"Color Clip Dialog"' in got and 'button "OK"' in got and 'button "Cancel"' in got)
answer = click('button "Create Folder"')
expect("a click behind the dialog is refused", lambda: answer, lambda got: got.startswith('status: failed\nerror: The dialog "Color Clip Dialog" is open.'))
answer = call("handle_dialog", button="Maybe")
expect("a button the dialog lacks is refused", lambda: answer, lambda got: got.startswith('status: failed\nerror: The dialog "Color Clip Dialog" has no button "Maybe".'))
call("handle_dialog", button="OK")
expect('handle_dialog "OK" closes the dialog', windows, lambda got: got == [main])
expect("the new clip is in the Project Bin", clips_in_bin, lambda got: len(got) == 4)

before = in_bin()
use("type", 'editabletext "Bin Search"', text="Folder")
expect('type writes in "Bin Search"', lambda: field("text", "Bin Search"), lambda got: got == "Folder")
expect("the Project Bin shows what matches", in_bin, lambda got: "Folder" in got and len(got) < len(before))
use("type", 'editabletext "Bin Search"', text="")
expect("type replaces the old text", lambda: (field("text", "Bin Search"), in_bin()), lambda got: got == ("", before))
answer = use("type", 'button "Create Folder"', text="x")
expect("type in a button is refused", lambda: answer, lambda got: got == 'status: failed\nerror: button "Create Folder" takes no text.')
click('pagetab "Project Monitor"')
use("type", 'spinbox "Position"', text="00:00:02:00", submit=True)
expect("type with Enter moves the playhead", lambda: (field("spin button", "Position"), call("snapshot").split("\n")[0]),
       lambda got: got[0] == "00:00:02:00" and got[1].endswith("playhead 50"))
