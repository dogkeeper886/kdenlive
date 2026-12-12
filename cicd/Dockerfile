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
