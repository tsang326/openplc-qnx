# SPDX-License-Identifier: GPL-3.0-only
# Minimal x86_64 Linux host for QNX SDP 8.0 tools (QSC CLI + cross toolchain).
# Mounts only ~/qnx from the Mac at /home/dev (see run.sh). Not privileged.
FROM ubuntu:22.04
ARG DEBIAN_FRONTEND=noninteractive
ARG UID=501
ARG GID=20
RUN apt-get update && apt-get install -y --no-install-recommends \
      build-essential make cmake git python3 python3-venv ca-certificates \
      libgtk-3-0 libxtst6 libswt-gtk-4-java unzip file procps locales sudo \
    && locale-gen en_US.UTF-8 && rm -rf /var/lib/apt/lists/*
ENV LANG=en_US.UTF-8 LC_ALL=en_US.UTF-8
RUN (getent group ${GID} || groupadd -g ${GID} devgrp) && useradd -u ${UID} -g ${GID} -d /home/dev -M -s /bin/bash dev
USER dev
WORKDIR /home/dev
CMD ["bash","-l"]
