#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
# SPDX-FileCopyrightText: 2026 dogkeeper886

# What a user must see when Kdenlive launches and works. Run it with: cicd/on-desktop.sh check-launch
# When the window changed on purpose: look at logs/check-launch.png in ~/kdenlive-ci, then copy it to launch-reference.png.

from window import clips_in_bin, enabled, expect, likeness, press, start, status_bar, windows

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
