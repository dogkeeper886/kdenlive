#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
# SPDX-FileCopyrightText: 2026 dogkeeper886

# What a user must see when Kdenlive launches and works. check-launch.sh runs this on a private desktop.
# As in Playwright, each expect reads the window again until it is true or its time runs out.
# dogtail reads the window from outside, through the list of parts Kdenlive gives to screen readers.
# When the window changed on purpose: look at logs/launch.png in ~/kdenlive-ci, then copy it to launch-reference.png.

import os
import re
import subprocess
import sys
import tempfile
import time

from dogtail import tree
from dogtail.hermetic.session import dump_tree

LOGS = "/kdenlive/logs/launch"
kdenlive = None


def start(*arguments):
    """Start Kdenlive like a new user: with settings nobody has changed."""
    global kdenlive
    if kdenlive:
        kdenlive.kill()
        kdenlive.wait()
    local = tempfile.mkdtemp()
    os.symlink("/kdenlive/prefix", local + "/prefix")
    kdenlive = subprocess.Popen([".claude/skills/kdenlive-build/build.sh", "run", *arguments], stdout=open(LOGS + ".log", "wb"),
                                stderr=subprocess.STDOUT, env={**os.environ, "KDENLIVE_LOCAL": local, "QT_LINUX_ACCESSIBILITY_ALWAYS_ON": "1"})


def app():
    return next(a for a in tree.root.children if a.name == "kdenlive")


def parts(role, name=None, inside=None):
    return (inside or app()).findChildren(lambda n: n.roleName == role and name in (None, n.name))


def windows():
    return [w.name for w in app().children if w.showing]


def clips_in_bin():
    return [n.name for n in parts("table cell", "Color Clip") if n.showing]


def status_bar():
    return [n.name.strip() for bar in parts("status bar") for n in parts("label", inside=bar) if n.name]


def enabled(*names):
    return {name: parts("push button", name)[0].sensitive for name in names}


def picture():
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "x11grab", "-draw_mouse", "0", "-video_size", "1280x800",
                    "-i", os.environ["DISPLAY"], "-frames:v", "1", LOGS + ".png"], check=True)


def likeness():
    """1.0 is the same picture as the reference. Without the menu bar it is 0.993."""
    picture()
    result = subprocess.run(["ffmpeg", "-i", "cicd/launch-reference.png", "-i", LOGS + ".png", "-lavfi", "ssim", "-f", "null", "-"],
                            capture_output=True, text=True)
    return float(re.search(r"All:([0-9.]+)", result.stderr).group(1))


def fail(message):
    print("FAILED", message)
    picture()
    try:
        open(LOGS + ".txt", "w").write(dump_tree(app(), max_depth=30))
    except Exception:  # a Kdenlive that stopped has no parts to write down
        pass
    print("see launch.log, launch.png and launch.txt in ~/kdenlive-ci/logs")
    sys.exit(1)


def expect(what, read, is_right, seconds=15):
    deadline = time.time() + seconds
    while True:
        if kdenlive.poll() is not None:
            print("".join(open(LOGS + ".log", errors="replace").readlines()[-3:]), end="")
            fail(f"{what}: Kdenlive stopped by itself, exit code {kdenlive.returncode}")
        try:
            got = read()
        except Exception as error:  # a part can disappear while it is being read
            got = f"nothing to read: {error!r}"
        else:
            if is_right(got):
                print("ok", what)
                return
        if time.time() > deadline:
            fail(f"{what}: after {seconds} seconds there is {got}")
        time.sleep(0.5)


def press(role, name, window=None):
    """Press a button or menu item. The next expect checks what it did."""
    def ready():
        inside = next(w for w in app().children if w.name == window) if window else None
        return [n for n in parts(role, name, inside) if n.sensitive]
    expect(f'"{name}" can be pressed', ready, bool)
    try:
        ready()[0].do_action_named("Press")
    except Exception:  # no answer comes back while a dialog it opened is waiting
        pass


title = "test-mix / DV/DVD PAL — Kdenlive"
start("/tmp/test-mix.kdenlive")
expect(f'the window title is "{title}"', windows, lambda got: title in got, 60)
expect("the Project Bin lists 3 color clips", clips_in_bin, lambda got: len(got) == 3)
expect('the status bar says "4 clips"', status_bar, lambda got: "4 clips |" in got)
expect("Save and Undo are disabled", lambda: enabled("Save", "Undo"), lambda got: not any(got.values()))
expect("the window looks like launch-reference.png", likeness, lambda got: got >= 0.999, 30)
expect("no dialog or other window is open", windows, lambda got: got == [title])

start("--no-welcome")
expect("an empty project opens", windows, lambda got: got == ["Untitled / HD 1080p 25 fps — Kdenlive"], 60)
press("menu item", "Add Color Clip…")
press("push button", "OK", window="Color Clip Dialog")
expect("the Project Bin lists the new clip", clips_in_bin, lambda got: len(got) == 1)
press("push button", "Insert Clip Zone in Timeline")
press("push button", "Insert Clip Zone in Timeline")
press("menu item", "Switch Monitor")  # moves the focus from the Project Bin to the timeline
press("menu item", "Select All")
expect('the status bar says "2 items selected (00:10:00)"', status_bar, lambda got: "2 items selected (00:10:00) |" in got)
