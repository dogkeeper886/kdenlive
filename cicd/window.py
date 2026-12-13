# SPDX-License-Identifier: CC0-1.0
# SPDX-FileCopyrightText: 2026 dogkeeper886

# Starts Kdenlive, reads its window from outside and expects what a user must see. The checks use this.
# As in Playwright, each expect reads the window again until it is true or its time runs out.
# dogtail reads the window through the list of parts Kdenlive gives to screen readers.

import os
import re
import subprocess
import sys
import tempfile
import time

from dogtail import tree
from dogtail.hermetic.session import dump_tree

LOGS = os.environ["LOGS"]
kdenlive = None


def start(*arguments, settings=""):
    """Start Kdenlive like a new user: with no settings but the given ones."""
    global kdenlive
    if kdenlive:
        kdenlive.kill()
        kdenlive.wait()
    local = tempfile.mkdtemp()
    os.symlink("/kdenlive/prefix", local + "/prefix")
    os.makedirs(local + "/run-settings/config")
    open(local + "/run-settings/config/kdenliverc", "w").write(settings)
    kdenlive = subprocess.Popen([".claude/skills/kdenlive-build/build.sh", "run", *arguments], stdout=open(LOGS + ".log", "wb"),
                                stderr=subprocess.STDOUT, env={**os.environ, "KDENLIVE_LOCAL": local, "QT_LINUX_ACCESSIBILITY_ALWAYS_ON": "1"})


def project_with_names(*names):
    """A copy of the test project that has these names for its green, red and white clip."""
    project = open("/tmp/test-mix.kdenlive").read()
    for clip, name in zip("234", names):
        project = re.sub(f'>Color Clip<((?:(?!</producer>).)*"kdenlive:id">{clip}<)', rf'>{name}<\1', project, flags=re.S)
    open("/tmp/names.kdenlive", "w").write(project)
    return "/tmp/names.kdenlive"


def app():
    return next(a for a in tree.root.children if a.name == "kdenlive")


def parts(role=None, name=None, inside=None):
    return (inside or app()).findChildren(lambda n: role in (None, n.roleName) and name in (None, n.name))


def windows():
    return [w.name for w in app().children if w.showing]


def in_bin():
    """What the Project Bin lists, or nothing when another tab hides it."""
    panel = parts("filler", "Project Bin")[0]
    return [n.name for n in parts("table cell", inside=panel) if n.showing and panel.showing]


def clips_in_bin():
    return [name for name in in_bin() if name == "Color Clip"]


def whole_window():
    """Every visible part with its name and whether it can be used, to see if anything changed."""
    return [(n.roleName, n.name, n.sensitive) for n in parts() if n.showing]


def status_bar():
    return [n.name.strip() for bar in parts("status bar") for n in parts("label", inside=bar) if n.name]


def nameless():
    """The visible buttons and fields that have neither a name nor a tooltip, each with the named parts around it."""
    kinds = ("push button", "toggle button", "check box", "radio button", "combo box", "spin button", "slider", "text")
    found = parts(name="") + parts(name="...")
    return [(n.roleName, around(n)) for n in found if n.roleName in kinds and n.showing and not n.description]


def around(part):
    """The names of the parts that hold this one, from the inside out."""
    names = []
    while part := part.parent:
        names += [part.name] if part.name else []
    return names


def field(role, name):
    """The text in this field."""
    return next(n.text for n in parts(role, name) if n.showing)


def shown_in_stack():
    """The labels of the panel that shows the effects of the selected clip. A narrow panel shows "Gree…ects"."""
    return [n.name for n in parts("label", inside=parts("filler", "Effect/Composition Stack")[0]) if n.name]


def enabled(*names):
    return {name: parts("push button", name)[0].sensitive for name in names}


def picture():
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "x11grab", "-draw_mouse", "0", "-video_size", "1280x800",
                    "-i", os.environ["DISPLAY"], "-frames:v", "1", LOGS + ".png"], check=True)


def likeness(reference="cicd/launch-reference.png", image=None):
    """How much the screen, or the image, is like the reference. 1.0 is the same picture. Without the menu bar it is 0.993."""
    if not image:
        picture()
    result = subprocess.run(["ffmpeg", "-i", reference, "-i", image or LOGS + ".png", "-lavfi", "ssim", "-f", "null", "-"],
                            capture_output=True, text=True)
    return float(re.search(r"All:([0-9.]+)", result.stderr).group(1))


def fail(message):
    print("FAILED", message)
    picture()
    try:
        open(LOGS + ".txt", "w").write(dump_tree(app(), max_depth=30))
    except Exception:  # a Kdenlive that stopped has no parts to write down
        pass
    print(f"see {os.path.basename(LOGS)}.log, .png and .txt in ~/kdenlive-ci/logs")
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
