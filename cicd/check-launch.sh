#!/bin/bash
# SPDX-License-Identifier: CC0-1.0
# SPDX-FileCopyrightText: 2026 dogkeeper886

# Start the Kdenlive that build-in-container.sh built on a private desktop, GNOME's window manager on a
# virtual screen, and check it with the expects in check-launch.py. Nothing on the real desktop changes.
set -eo pipefail
cd "$(dirname "$0")/.."
if [ ! -e /.dockerenv ]; then
  exec docker run --rm --init --cpus="${CPUS:-4}" --user "$(id -u):$(id -g)" \
    -v /etc/passwd:/etc/passwd:ro -v "$PWD:/src:ro" -v "${KDENLIVE_CI:-$HOME/kdenlive-ci}:/kdenlive" -w /src kdenlive-builder cicd/check-launch.sh
fi

for file in log txt png; do : >"/kdenlive/logs/launch.$file"; done # a crash must not leave the last run's picture
# The playhead goes inside a clip, so the picture also proves that the monitor shows video
sed 's/position">464</position">300</' tests/dataset/test-mix.kdenlive >/tmp/test-mix.kdenlive
export HOME=$(mktemp -d) XDG_RUNTIME_DIR=$(mktemp -d) DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1 GSETTINGS_BACKEND=memory PYTHONUNBUFFERED=1

Xvfb $DISPLAY -screen 0 1280x800x24 -nolisten tcp >/tmp/screen.log 2>&1 &
for _ in {1..100}; do [ -e /tmp/.X11-unix/X99 ] && break; sleep 0.1; done
exec dbus-run-session -- bash -c '
  mutter --x11 >/tmp/desktop.log 2>&1 &
  for _ in {1..100}; do xprop -root _NET_SUPPORTING_WM_CHECK | grep -q "window id" && break; sleep 0.1; done
  exec cicd/check-launch.py 2>&1' 2>/tmp/session.log
