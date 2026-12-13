#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
# SPDX-FileCopyrightText: 2026 dogkeeper886

# What must happen in Kdenlive when an agent does the job in check-agent.sh, which starts this.

import os

from window import expect, field, in_bin, shown_in_stack, project_with_names, start, windows

os.environ["XDG_RUNTIME_DIR"] = "/kdenlive/agent"  # A folder outside the container, so kdenlive_mcp there finds this Kdenlive
start(project_with_names("First", "Second", "Third"), settings="[misc]\nagentControl=true\n")
expect("the project opens", windows, lambda got: got == ["names / DV/DVD PAL — Kdenlive"], 60)
wait = int(os.environ["AGENT_SECONDS"])
expect("the agent made a folder", in_bin, lambda got: "Folder" in got, wait)
expect("the agent added a color clip and closed the dialog", lambda: (in_bin(), len(windows())), lambda got: "Color Clip" in got[0] and got[1] == 1, wait)
expect('the agent typed in "Bin Search"', lambda: (field("text", "Bin Search"), in_bin()), lambda got: got == ("Folder", ["Folder"]), wait)
expect("the agent selected the clip", shown_in_stack, lambda got: any(label.startswith("Sec") for label in got), wait)
expect("the agent is done, and Kdenlive still runs", lambda: os.path.exists("/kdenlive/agent/done"), bool, wait)
