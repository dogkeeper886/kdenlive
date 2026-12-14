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
import wave
import xml.etree.ElementTree as xml

from window import LOGS, app, around, clips_in_bin, enabled, expect, field, in_bin, likeness, nameless, parts, picture, press, project_with_names, shown_in_stack, start, whole_window, windows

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


def ref(part, inside=""):
    """The number of this part in a new snapshot."""
    return re.search(r"\[ref=(e\d+)\]", next(path for path in listed(part) if inside in " ".join(path))[-1]).group(1)


def use(tool, part, **arguments):
    """Call a tool on this part by its number in a new snapshot, and return the answer."""
    expect(f"snapshot lists {part}", lambda: listed(part) or call("snapshot"), lambda got: isinstance(got, list))
    return call(tool, ref=ref(part), **arguments)


def click(part):
    return use("click", part)


def screenshot(**arguments):
    """Save the picture the tool answers with, and return its path."""
    reply = ask("tools/call", name="take_screenshot", arguments=arguments)
    if "result" not in reply or reply["result"]["content"][0]["type"] != "image":
        raise ValueError(reply)
    open("/tmp/screenshot.png", "wb").write(base64.b64decode(reply["result"]["content"][0]["data"]))
    return "/tmp/screenshot.png"


def watch(start, end):
    """Let the tool watch a range. Returns its text and the path of its picture."""
    reply = ask("tools/call", name="watch", arguments={"from": start, "to": end})
    if "result" not in reply or len(reply["result"]["content"]) != 2:
        raise ValueError(reply)
    words, image = reply["result"]["content"]
    open("/tmp/watched.png", "wb").write(base64.b64decode(image["data"]))
    return words["text"], "/tmp/watched.png"


def shown_frames(words):
    """The frames in the picture, in order: their numbers, and the clip that starts there."""
    return [(int(number), clip) for number, clip in re.findall(r'^  (\d+)(?: starts "(.*)")?$', words, re.M)]


def cells(image, count):
    """Cut the frames out of the picture: four in a row, 392 pixels wide, with the number in the top left corner."""
    for index in range(count):
        cell = f"/tmp/cell-{index}.png"
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", image, "-vf", f"crop=392:180:{index % 4 * 392}:{index // 4 * 220 + 40}", cell], check=True)
        yield cell


def loud_parts(image, start, end):
    """The frames where the drawing of the sound, in the lowest 160 pixels, is higher than a third."""
    pixels = subprocess.run(["ffmpeg", "-v", "error", "-i", image, "-vf", "crop=iw:160:0:ih-160,extractplanes=g", "-f", "rawvideo", "-"], capture_output=True, check=True).stdout
    width = len(pixels) // 160
    row = pixels[106 * width:107 * width]
    return [start + x * (end - start) / width for x in range(width) if row[x] > 120]


def likeness_of(name):
    """How much this window in the tool's picture is like the same window on the screen. The tool leaves the title bars out."""
    window, main = (next(w for w in app().children if w.name.endswith(end)) for end in (name, "— Kdenlive"))
    picture()
    for image, (left, top), cut in (LOGS + ".png", (0, 0), "/tmp/on-screen.png"), (screenshot(), main.position, "/tmp/in-picture.png"):
        area = "crop={}:{}:{}:{}".format(*window.size, window.position[0] - left, window.position[1] - top)
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", image, "-vf", area, cut], check=True)
    return likeness("/tmp/on-screen.png", "/tmp/in-picture.png")


def rendered(project, frame, size="768:576"):
    """This frame of the project file, rendered by MLT without Kdenlive."""
    libraries = {**os.environ, "LD_LIBRARY_PATH": "/kdenlive/prefix/lib64:/kdenlive/prefix/lib", "QT_QPA_PLATFORM": "offscreen"}
    subprocess.run(["/kdenlive/prefix/bin/melt", project, f"in={frame}", f"out={frame}", "-consumer", "avformat:/tmp/melt.png", "vcodec=png", "f=image2", "real_time=-1"],
                   env=libraries, capture_output=True, check=True)
    # The pixels of this DV project are not square, and a picture's are
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", "/tmp/melt.png", "-vf", f"scale={size},setsar=1", "/tmp/rendered.png"], check=True)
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

# The numbers are those of the playlists in the project file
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


project = project_with_names("Green", "Red", "White")
start(project, settings="[misc]\nagentControl=true\n")
expect("the project opens", windows, lambda got: got == ["names / DV/DVD PAL — Kdenlive"], 60)
expect("snapshot lists every track, clip and gap", lambda: "\n".join(listed_timeline()), lambda got: got == timeline)
for clip, name in ('clip "Red" start=536 length=324', "Red"), ('clip "Green" start=127 length=137', "Green"):
    answer = click(clip)
    expect(f"Kdenlive shows {name} as the selected clip", shown_in_stack, lambda got: any(label.startswith(name[:3]) for label in got))
    expect("snapshot marks it alone as selected", lambda: [line for line in listed_timeline() if "[selected]" in line], lambda got: got == [clip + " [selected]"])

expect("take_screenshot shows the window as it is on the screen", lambda: likeness_of(windows()[0]), lambda got: got > 0.999)
for frame in 200, 600:  # in the two fades
    expect(f"take_screenshot shows frame {frame} as melt renders it", lambda: likeness(rendered(project, frame), screenshot(frame=frame)), lambda got: got == 1)  # five frames later is 0.9999
expect("the playhead stayed where it was", lambda: call("snapshot").split("\n")[0], lambda got: got.endswith("playhead 300"))
expect("a frame outside the project is refused", lambda: call("take_screenshot", frame=5000), lambda got: got == "status: failed\nerror: The project has no frame 5000. Its last one is 972.")


def saved_clips(project):
    """The start and length of each clip, track by track from the top, in the project file that Kdenlive saves."""
    if enabled("Save")["Save"]:
        press("push button", "Save")
    expect("the project is saved", lambda: enabled("Save"), lambda got: got == {"Save": False})
    tree, tracks = xml.parse(project), []
    playlists = {playlist.get("id"): playlist for playlist in tree.iter("playlist")}
    for track in [tractor for tractor in tree.iter("tractor") if tractor.find("track").get("producer") in playlists]:
        tracks.insert(0, [])
        for playlist in track.findall("track"):
            position = 0
            for item in playlists[playlist.get("producer")]:
                start, end = (frames(item.get(key)) if item.get(key) else None for key in ("in", "out"))
                length = frames(item.get("length")) if item.tag == "blank" else end - start + 1 if item.tag == "entry" else 0
                tracks[0] += [(position, length)] if item.tag == "entry" else []
                position += length
        tracks[0].sort()
    return tracks


def frames(time):
    hours, minutes, seconds = time.split(":")
    return round((int(hours) * 3600 + int(minutes) * 60 + float(seconds)) * 25)


def revision(answer):
    return int(re.findall(r"revision:? (\d+)", answer)[-1])


def cut_range(start, end, revision, **arguments):
    return call("cut_range", **{"from": start, "to": end, "revision": revision}, **arguments)


whole = [[(536, 324), (536, 437)], [(127, 137), (127, 337), (364, 100)], [], []]
cut = [[(476, 324), (476, 437)], [(127, 137), (127, 153), (280, 124), (304, 100)], [], []]
expect("undo with nothing to undo is refused", lambda: call("undo", revision=revision(call("snapshot"))), lambda got: got == "status: failed\nerror: There is nothing to undo.")
first = revision(call("snapshot"))
answer = cut_range(280, 340, first)
press("push button", "Save")
press("push button", "OK")  # The test project is of an older version, and Kdenlive says that it keeps a copy of it
expect("cut_range removes the range on every track and closes the gap", lambda: saved_clips(project), lambda got: got == cut)
expect("the answer says what the cut changed", lambda: answer, lambda got: got.startswith("status: completed\n") and "+ gap start=0 length=476" in got and revision(got) > first)
expect("the answer counts the clips that only moved", lambda: answer, lambda got: "\n  ~ 3 clips moved by -60 frames, the first one to 304\n" in got and "start=304" not in got)

answer = cut_range(280, 340, first)
expect("a cut that an older snapshot asks for is refused", lambda: answer,
       lambda got: got == f"status: failed\nerror: The project changed after revision {first}. Take a new snapshot, since positions may have moved.")
for begin, end in (340, 280), (800, 5000), (-1, 10):
    answer = cut_range(begin, end, revision(call("snapshot")))
    expect(f"cutting {begin} to {end} is refused", lambda: answer, lambda got: got == "status: failed\nerror: The project goes from 0 to 913, and a range must end after it starts.")
answer = call("undo", revision=revision(call("snapshot")))
expect("undo brings back what was cut", lambda: saved_clips(project), lambda got: got == whole)
expect("the answer names what it undid", lambda: answer, lambda got: re.match(r"status: completed\nmessages:\n  Undone: \d\d:\d\d Extract zone\n", got))

call("click", ref=ref('button "Lock track"', inside='grouping "V1"'))
answer = cut_range(280, 340, revision(call("snapshot")))
expect("a cut on a locked track is refused with a clear error", lambda: answer, lambda got: got == "status: failed\nerror: Track V1 is locked. Unlock it, or leave it out of tracks.")
expect("the refused cut changed nothing", lambda: saved_clips(project), lambda got: got == whole)
cut_range(280, 340, revision(call("snapshot")), tracks=[ref('track "V2"')])
expect("cut_range leaves the other tracks alone", lambda: saved_clips(project), lambda got: got == [cut[0]] + whole[1:])

# A recording with noise for a voice and a quiet room behind it. It is silent from 3 to 5 seconds, but for a click in the
# middle, for half a second at 8, and from 12 to 15.
voice = "1-between(t,3,5)-between(t,8,8.5)-between(t,12,15)+between(t,4,4.05)"
subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", "testsrc=s=hd1080:r=25:d=18", "-f", "lavfi", "-i", f"anoisesrc=a=0.1:d=18:seed=1,volume='{voice}':eval=frame:precision=double",
                "-f", "lavfi", "-i", "anoisesrc=a=0.003:d=18:seed=2", "-filter_complex", "[1][2]amix=normalize=0", "-c:v", "mjpeg", "-q:v", "20", "-c:a", "pcm_s16le", "/tmp/recording.avi"], check=True)


def pauses(answer):
    return [(int(start), int(end)) for start, end in re.findall(r"from=(\d+) to=(\d+)", answer)]


start("--no-welcome", settings="[misc]\nagentControl=true\n")
expect("an empty project opens", windows, lambda got: got == ["Untitled / HD 1080p 25 fps — Kdenlive"], 60)
click('buttonmenu "Add Clip or Folder…"')
use("type", 'combobox "Name:"', text="/tmp/recording.avi")
call("handle_dialog", button="OK")
expect("the recording is in the Project Bin", in_bin, lambda got: "recording.avi" in got, 60)
expect("Kdenlive asks whether to change the project to the recording's format", windows, lambda got: len(got) == 2)
call("handle_dialog", button="Cancel")
click('treeitem "recording.avi"')
click('button "Insert Clip Zone in Timeline"')
expect("the recording is in the timeline", lambda: listed('clip "recording.avi" start=0 length=450'), lambda got: len(got) == 2)
answer = use("find_pauses", 'track "A1"')
expect("find_pauses finds the two long pauses, in spite of the click", lambda: pauses(answer) or answer,
       lambda got: len(got) == 2 and all(abs(a - b) <= 2 for found, real in zip(got, [(75, 125), (300, 375)]) for a, b in zip(found, real)))
expect("find_pauses with min_length finds the short one too", lambda: pauses(use("find_pauses", 'track "A1"', min_length=10)), lambda got: len(got) == 3 and abs(got[1][0] - 200) <= 2)
expect("find_pauses with a threshold below the room's noise finds none", lambda: use("find_pauses", 'track "A1"', threshold=-70), lambda got: "\npauses: nothing\n" in got)
expect("find_pauses on a track without sound is refused", lambda: use("find_pauses", 'track "V1"'), lambda got: got == 'status: failed\nerror: "V1" has no sound. Name an audio track, or a clip on one.')

# The whole job: cut the pauses, from the last to the first, but leave 15 frames after the voice and 9 before it
clips = [(0, 450)]
for begin, end in reversed(pauses(answer)):
    begin, end = begin + 15, end - 9
    cut_range(begin, end, revision(call("snapshot")))
    clips = [(0, begin), (begin, clips[0][1] - end)] + [(at - end + begin, length) for at, length in clips[1:]]
    expect(f"after the cut from {begin} to {end}, snapshot shows {sum(length for _, length in clips)} frames without a gap",
           lambda: [(int(a), int(b)) for a, b in re.findall(r'clip "recording.avi" start=(\d+) length=(\d+)', call("snapshot"))], lambda got: got == clips * 2)
click('button "Save"')
use("type", 'editabletext "File name:"', text="/tmp/job.kdenlive")
call("handle_dialog", button="Save")
expect("the project is saved under its new name", windows, lambda got: got == ["job / HD 1080p 25 fps — Kdenlive"])
expect("the saved project has these clips", lambda: saved_clips("/tmp/job.kdenlive"), lambda got: got == [[], clips, clips, []])
start("/tmp/job.kdenlive", settings="[misc]\nagentControl=true\n")
expect("the project opens again with the same clips", lambda: len(listed('clip "recording.avi"')), lambda got: got == 2 * len(clips), 60)
expect("no dialog is open", windows, lambda got: got == ["job / HD 1080p 25 fps — Kdenlive"])

# The way the owner records: one recording per screen, and quiet while reading the notes. The second one ends soon after
# the last word, so the 15 frames to leave after it reach into the third one.
recordings = {"terminal.avi": ("smptehdbars", "between(t,1.6,4)"), "grafana.avi": ("testsrc", "between(t,1.5,5.6)"), "dashboard.avi": ("testsrc2", "between(t,2,4.8)")}
for name, (screen, voice) in recordings.items():
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", f"{screen}=s=hd1080:r=25:d=6", "-f", "lavfi", "-i", f"anoisesrc=a=0.1:d=6:seed=1,volume='{voice}':eval=frame:precision=double",
                    "-vf", "scale=out_color_matrix=bt709", "-c:v", "utvideo", "-pix_fmt", "yuv420p", "-colorspace", "bt709", "-c:a", "pcm_s16le", "/tmp/" + name], check=True)
start("--no-welcome", settings="[misc]\nagentControl=true\n")
expect("an empty project opens for three recordings", windows, lambda got: got == ["Untitled / HD 1080p 25 fps — Kdenlive"], 60)
for name in recordings:
    click('buttonmenu "Add Clip or Folder…"')
    use("type", 'combobox "Name:"', text="/tmp/" + name)
    call("handle_dialog", button="OK")
    expect(f"{name} is in the Project Bin", in_bin, lambda got: name in got, 60)
    click(f'treeitem "{name}"')
    click('button "Insert Clip Zone in Timeline"')


def in_timeline():
    """The clips of the first video track, as snapshot lists them."""
    return [(name, int(start), int(length)) for name, start, length in re.findall(r'clip "(\w+.avi)" start=(\d+) length=(\d+)', call("snapshot").split('track "A1"')[0])]


expect("the three recordings follow each other", in_timeline, lambda got: got == [("terminal.avi", 0, 150), ("grafana.avi", 150, 150), ("dashboard.avi", 300, 150)])
quiet = pauses(use("find_pauses", 'track "A1"'))
expect("find_pauses finds the pauses that run from one recording into the next", lambda: quiet,
       lambda got: len(got) == 4 and all(abs(a - b) <= 2 for found, real in zip(got, [(0, 40), (100, 187), (290, 350), (420, 450)]) for a, b in zip(found, real)))
begin, end = quiet[2][0] + 15, quiet[2][1] - 9
cut_range(begin, end, revision(call("snapshot")))
click('button "Save"')
use("type", 'editabletext "File name:"', text="/tmp/three.kdenlive")
call("handle_dialog", button="Save")
expect("the three recordings are saved", windows, lambda got: got == ["three / HD 1080p 25 fps — Kdenlive"])
words, image = watch(250, 350)
shown = shown_frames(words)
expect("watch shows both sides of each cut, so the scrap of the dashboard is seen", lambda: shown,
       lambda got: len(got) == 12 and {(299, ""), (300, "dashboard.avi"), (begin - 1, ""), (begin, "dashboard.avi")} <= set(got))
for (number, _), cell in zip(shown, cells(image, len(shown))):
    melted = rendered("/tmp/three.kdenlive", number, "392:220:flags=area,crop=392:180:0:40")
    expect(f"watch shows frame {number} as melt renders it", lambda: likeness(melted, cell), lambda got: got > 0.99)  # the next frame is 0.989
loud = loud_parts(image, 250, 350)
expect("the drawing of the sound is high while the voice speaks, and low in the pause", lambda: (min(loud), max(f for f in loud if f < 300), min(f for f in loud if f > 300)),
       lambda got: got[0] < 251 and abs(got[1] - 290) <= 2 and abs(got[2] - (begin + 9)) <= 2)
call("undo", revision=revision(call("snapshot")))
cut_range(300, end, revision(call("snapshot")))
expect("after undo and a cut at the edge of the recording, the scrap is gone", lambda: [cut for cut in shown_frames(watch(250, 350)[0]) if cut[1]], lambda got: got == [(300, "dashboard.avi")])
call("click", ref=ref('button "Mute"', inside='grouping "A1"'))
expect("watch draws the sound of the finished video, so a muted track is silent", lambda: loud_parts(watch(250, 350)[1], 250, 350), lambda got: got == [])
expect("watch refuses a range outside the project", lambda: call("watch", **{"from": 300, "to": 5000}), lambda got: got.startswith("status: failed\nerror: The project goes from 0 to "))
expect("watch shows every frame of a range with fewer than 12", lambda: shown_frames(watch(298, 302)[0]), lambda got: got == [(298, ""), (299, ""), (300, "dashboard.avi"), (301, "")])
expect("listen says how to set up speech recognition", lambda: call("listen", **{"from": 0, "to": 100}), lambda got: got.startswith("status: failed\nerror: ") and "Settings > Configure Kdenlive > Plugins" in got)

# The owner says a sentence, stops, and says it again. A synthetic voice speaks at 1, 5 and 9 seconds
for number, sentence in enumerate(("The power goes up to two hundred watts.", "The power goes up to two hundred watts.", "The model is in memory.")):
    subprocess.run(["flite", "-voice", "slt", "-t", sentence, "-o", f"/tmp/sentence-{number}.wav"], check=True)
subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", "testsrc=s=hd1080:r=25:d=12", "-i", "/tmp/sentence-0.wav", "-i", "/tmp/sentence-1.wav", "-i", "/tmp/sentence-2.wav",
                "-filter_complex", "[1]aresample=48000,adelay=1000[a];[2]aresample=48000,adelay=5000[b];[3]aresample=48000,adelay=9000[c];[a][b][c]amix=3:normalize=0,apad=whole_dur=12[d]",
                "-map", "0", "-map", "[d]", "-vf", "scale=out_color_matrix=bt709", "-c:v", "utvideo", "-pix_fmt", "yuv420p", "-colorspace", "bt709", "-c:a", "pcm_s16le", "/tmp/spoken.avi"], check=True)


def heard(start, end):
    """The lines of listen: the first and the last frame, and the words with their frames."""
    answer = call("listen", **{"from": start, "to": end})
    lines = re.findall(r"^  from=(\d+) to=(\d+) loudness=(-?\d+) dB: (.*)$", answer, re.M)
    return [(int(first), int(last), " ".join(re.findall(r"\[\d+\](\S+)", words)), [int(at) for at in re.findall(r"\[(\d+)\]", words)]) for first, last, _, words in lines] or answer


start("--no-welcome", settings="[misc]\nagentControl=true\n[speech]\nspeechEngine=vosk\nspeech_system_python=true\nspeech_system_python_path=/usr/bin/python3\n"
      "vosk_folder_path=/opt/speechmodels\nvosk_text_model=vosk-model-small-en-us-0.15\n")
expect("an empty project opens for a spoken recording", windows, lambda got: got == ["Untitled / HD 1080p 25 fps — Kdenlive"], 60)
click('buttonmenu "Add Clip or Folder…"')
use("type", 'combobox "Name:"', text="/tmp/spoken.avi")
call("handle_dialog", button="OK")
expect("spoken.avi is in the Project Bin", in_bin, lambda got: "spoken.avi" in got, 60)
expect("listen says that the timeline is empty", lambda: call("listen", **{"from": 0, "to": 100}), lambda got: got == "status: failed\nerror: The timeline is empty, or no project is open. Take a snapshot.")
click('treeitem "spoken.avi"')
for name in "Sequence", "Insertion", "Insert Clip Zone in Timeline":  # With speech recognition, the window starts too narrow to show the button
    click(f'menuitem "{name}"')
take = "the power goes up to two hundred watts"
spoken = heard(0, 300)
expect("listen hears both takes and the sentence after them", lambda: [line[2] for line in spoken], lambda got: len(got) == 3 and got[:2] == [take, take] and "memory" in got[2])
expect("listen says at which frames they start", lambda: [line[0] for line in spoken], lambda got: all(0 <= at - second * 25 <= 8 for at, second in zip(got, (1, 5, 9))))
with wave.open("/tmp/sentence-0.wav") as sentence:
    ends = 25 * (1 + sentence.getnframes() / sentence.getframerate())
expect("every word has its frame, in order, and the sentence ends where the voice does", lambda: (spoken[0][3], spoken[0][1], ends),
       lambda got: len(got[0]) == 8 and got[0] == sorted(set(got[0])) and got[0][0] == spoken[0][0] and got[0][-1] < got[1] and abs(got[1] - ends) <= 8)
expect("listen to a part gives the same frames", lambda: heard(110, 210), lambda got: len(got) == 1 and got[0][2] == take and abs(got[0][0] - spoken[1][0]) <= 2)
cut_range(spoken[0][0], spoken[1][0], revision(call("snapshot")))
expect("after the cut of the first take, the sentence is heard once", lambda: [line[2] for line in heard(0, 300 - spoken[1][0] + spoken[0][0])], lambda got: len(got) == 2 and got[0] == take and "memory" in got[1])
call("click", ref=ref('button "Mute"', inside='grouping "A1"'))
expect("listen hears the finished video, so a muted track has no words", lambda: call("listen", **{"from": 0, "to": 100}), lambda got: "\nwords: nothing" in got)
expect("listen refuses a range outside the project", lambda: call("listen", **{"from": 100, "to": 5000}), lambda got: got.startswith("status: failed\nerror: The project goes from 0 to "))
