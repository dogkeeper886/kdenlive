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
# For check-mcp.py: flite speaks a test sentence, and the speech recognition that Kdenlive supports hears it
RUN dnf install -y --setopt=install_weak_deps=False flite unzip && dnf clean all && pip3 install vosk==0.3.45 srt==3.5.3 \
 && curl -fsSLo /tmp/model.zip https://alphacephei.com/vosk/models/vosk-model-small-en-us-0.15.zip \
 && echo "30f26242c4eb449f948e42cb302dd7a686cb29a3423a8367f99ff41780942498  /tmp/model.zip" | sha256sum -c \
 && unzip -q /tmp/model.zip -d /opt/speechmodels && rm /tmp/model.zip
