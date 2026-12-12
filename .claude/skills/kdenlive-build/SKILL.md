---
description: >-
  Kdenlive is a C++ program that compiles on the PC from this source folder.
  This PC runs Rocky Linux 9, which has no KDE Frameworks 6 and an MLT too old
  for this source. An agent that runs cmake alone stops at one missing library
  after another, and a finished build can still crash at the first window,
  because cmake never checks for the parts Kdenlive loads only when it starts.
  This skill asks the agent to build Kdenlive from the local source by the
  steps below.
---

Build Kdenlive from the local source:
1. On a PC that never built it, ask the user before you run `build.sh packages` beside this file, since it installs system packages with sudo.
2. Run `build.sh libs` in the background, until it prints `all libraries are ready`.
3. Run `build.sh app` after each change to the source.
4. Run `build.sh test`, and compare each failure with the one known on the unchanged 26.12.0 source: `titlertest`.
5. Ask the user before you open a window on their screen.
6. Run `build.sh run <file>` on a copy of a project, and check that the window shows its timeline.
7. When a step fails, read the log it names, fix the cause in `build.sh` or the source, and run that step again.
8. Report the result of the build, the tests and the window, each on its own.
