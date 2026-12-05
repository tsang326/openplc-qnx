#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Build the image once and start the qnx-build container (only ~/qnx is shared).
set -e
cd "$(dirname "$0")"
docker image inspect qnx800-host >/dev/null 2>&1 || docker build --platform linux/amd64 -t qnx800-host --build-arg UID=$(id -u) --build-arg GID=$(id -g) .
docker ps -a --format '{{.Names}}' | grep -qx qnx-build || docker create -it --name qnx-build --platform linux/amd64 -v "$HOME/qnx:/home/dev" qnx800-host
docker start qnx-build >/dev/null
echo started
