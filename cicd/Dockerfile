# SPDX-License-Identifier: CC0-1.0
# SPDX-FileCopyrightText: 2026 dogkeeper886

# The clean Rocky Linux 9 that CI builds Kdenlive in. It holds only the packages;
# build-in-container.sh keeps the libraries in a folder on the host.
FROM rockylinux/rockylinux:9
RUN dnf install -y epel-release dnf-plugins-core sudo git \
      https://mirrors.rpmfusion.org/free/el/rpmfusion-free-release-9.noarch.rpm \
 && dnf config-manager --set-enabled crb
COPY .claude/skills/kdenlive-build/build.sh /src/.claude/skills/kdenlive-build/
RUN /src/.claude/skills/kdenlive-build/build.sh packages && dnf clean all
# For on-desktop.sh: a virtual screen with GNOME's window manager, software drawing and fonts,
# ffmpeg to take and compare pictures, and dogtail to read the window
RUN dnf install -y --setopt=install_weak_deps=False xorg-x11-server-Xvfb xorg-x11-utils mutter mesa-dri-drivers \
      dbus-daemon at-spi2-core dejavu-sans-fonts dejavu-sans-mono-fonts ffmpeg python3-pip python3-gobject python3-pyatspi \
 && pip3 install dogtail==2.1.2 && dnf clean all
# For check-agent.sh: a Kdenlive built on a PC that has this library needs it here too
RUN dnf install -y --setopt=install_weak_deps=False libimobiledevice && dnf clean all
