#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
# SPDX-FileCopyrightText: 2026 dogkeeper886

# What each tool in mcp/ACTIONS.md must do. Run it with: cicd/on-desktop.sh check-mcp
# The tool acts through kdenlive_mcp, as an agent does. dogtail reads the result from outside, so a tool
# can't pass by saying "done".

import base64
import json
import os
import re
import subprocess

from window import LOGS, app, around, clips_in_bin, enabled, expect, field, in_bin, likeness, nameless, parts, picture, press, start, whole_window, windows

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


def screenshot(**arguments):
    """Save the picture the tool answers with, and return its path."""
    reply = ask("tools/call", name="take_screenshot", arguments=arguments)
    if "result" not in reply or reply["result"]["content"][0]["type"] != "image":
        raise ValueError(reply)
    open("/tmp/screenshot.png", "wb").write(base64.b64decode(reply["result"]["content"][0]["data"]))
    return "/tmp/screenshot.png"


def likeness_of(name):
    """How much this window in the tool's picture is like the same window on the screen. The tool leaves the title bars out."""
    window, main = (next(w for w in app().children if w.name.endswith(end)) for end in (name, "— Kdenlive"))
    picture()
    for image, (left, top), cut in (LOGS + ".png", (0, 0), "/tmp/on-screen.png"), (screenshot(), main.position, "/tmp/in-picture.png"):
        area = "crop={}:{}:{}:{}".format(*window.size, window.position[0] - left, window.position[1] - top)
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", image, "-vf", area, cut], check=True)
    return likeness("/tmp/on-screen.png", "/tmp/in-picture.png")


def rendered(project, frame):
    """This frame of the project file, rendered by MLT without Kdenlive."""
    libraries = {**os.environ, "LD_LIBRARY_PATH": "/kdenlive/prefix/lib64:/kdenlive/prefix/lib", "QT_QPA_PLATFORM": "offscreen"}
    subprocess.run(["/kdenlive/prefix/bin/melt", project, f"in={frame}", f"out={frame}", "-consumer", "avformat:/tmp/melt.png", "vcodec=png", "f=image2", "real_time=-1"],
                   env=libraries, capture_output=True, check=True)
    # The pixels of this DV project are not square, and a picture's are
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", "/tmp/melt.png", "-vf", "scale=768:576,setsar=1", "/tmp/rendered.png"], check=True)
    return "/tmp/rendered.png"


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
expect("take_screenshot shows the dialog as it is on the screen", lambda: likeness_of("Color Clip Dialog"), lambda got: got > 0.999)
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

# The same project, with a name for each colour. The numbers are those of the playlists in the project file.
project = open("/tmp/test-mix.kdenlive").read()
for clip, name in ("2", "Green"), ("3", "Red"), ("4", "White"):
    project = re.sub(f'>Color Clip<((?:(?!</producer>).)*"kdenlive:id">{clip}<)', rf'>{name}<\1', project, flags=re.S)
open("/tmp/colours.kdenlive", "w").write(project)
timeline = '''\
timeline
track "V2" video
gap start=0 length=536
clip "Red" start=536 length=324
clip "Green" start=536 length=437
track "V1" video
gap start=0 length=127
clip "Green" start=127 length=137
clip "Red" start=127 length=337
clip "Green" start=364 length=100
track "A1" audio
track "A2" audio'''


def listed_timeline():
    lines = call("snapshot").split("\n")
    return [re.sub(r" \[ref=e\d+\]", "", line.strip()[2:]) for line in lines[next(i for i, line in enumerate(lines) if line == "- timeline"):]]


def shown_in_stack():
    """The labels of the panel that shows the effects of the selected clip."""
    return [n.name for n in parts("label", inside=parts("filler", "Effect/Composition Stack")[0]) if n.name]


start("/tmp/colours.kdenlive", settings="[misc]\nagentControl=true\n")
expect("the project opens", windows, lambda got: got == ["colours / DV/DVD PAL — Kdenlive"], 60)
expect("snapshot lists every track, clip and gap", lambda: "\n".join(listed_timeline()), lambda got: got == timeline)
for clip, name in ('clip "Red" start=536 length=324', "Red"), ('clip "Green" start=127 length=137', "Green"):
    answer = click(clip)
    expect(f"Kdenlive shows {name} as the selected clip", shown_in_stack,
           lambda got: any(label.startswith(name[:3]) for label in got))  # a narrow panel shows "Gree…ects"
    expect("snapshot marks it alone as selected", lambda: [line for line in listed_timeline() if "[selected]" in line], lambda got: got == [clip + " [selected]"])

expect("take_screenshot shows the window as it is on the screen", lambda: likeness_of(windows()[0]), lambda got: got > 0.999)
for frame in 200, 600:  # in the two fades
    expect(f"take_screenshot shows frame {frame} as melt renders it", lambda: likeness(rendered("/tmp/colours.kdenlive", frame), screenshot(frame=frame)), lambda got: got == 1)  # five frames later is 0.9999
expect("the playhead stayed where it was", lambda: call("snapshot").split("\n")[0], lambda got: got.endswith("playhead 300"))
expect("a frame outside the project is refused", lambda: call("take_screenshot", frame=5000), lambda got: got == "status: failed\nerror: The project has no frame 5000. Its last one is 972.")
