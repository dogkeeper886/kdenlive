#!/bin/bash
# SPDX-License-Identifier: CC0-1.0
# SPDX-FileCopyrightText: 2026 dogkeeper886

# Run one check, such as "on-desktop.sh check-launch", with the Kdenlive that build-in-container.sh built.
# It gets a private desktop, GNOME's window manager on a virtual screen. Nothing on the real desktop changes.
set -eo pipefail
cd "$(dirname "$0")/.."
if [ ! -e /.dockerenv ]; then
  built=${KDENLIVE_CI:-$HOME/kdenlive-ci}
  # A build made outside a container looks for its parts at the path it was built with, so that path exists too
  exec docker run --rm --init --cpus="${CPUS:-4}" --user "$(id -u):$(id -g)" -e AGENT_SECONDS \
    -v /etc/passwd:/etc/passwd:ro -v "$PWD:/src:ro" -v "$built:/kdenlive" -v "$built:$built" -w /src kdenlive-builder cicd/on-desktop.sh "$1"
fi

export CHECK=cicd/$1.py LOGS=/kdenlive/logs/$1
for file in log txt png; do : >"$LOGS.$file"; done # a crash must not leave the last run's picture
# The playhead goes inside a clip, so the picture also proves that the monitor shows video
sed 's/position">464</position">300</' tests/dataset/test-mix.kdenlive >/tmp/test-mix.kdenlive
export HOME=$(mktemp -d) XDG_RUNTIME_DIR=$(mktemp -d) DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1 GSETTINGS_BACKEND=memory PYTHONUNBUFFERED=1

Xvfb $DISPLAY -screen 0 1280x800x24 -nolisten tcp >/tmp/screen.log 2>&1 &
for _ in {1..100}; do [ -e /tmp/.X11-unix/X99 ] && break; sleep 0.1; done
exec dbus-run-session -- bash -c '
  mutter --x11 >/tmp/desktop.log 2>&1 &
  for _ in {1..100}; do xprop -root _NET_SUPPORTING_WM_CHECK | grep -q "window id" && break; sleep 0.1; done
  exec "$CHECK" 2>&1' 2>/tmp/session.log
