#!/bin/sh
#
# Kvasir - The Distributed Relational Database
#
# Copyright (C) 2026 Tom Cully <mail@tomcully.com>
# Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
#
# Installs the newest libdannan-dev that debian/control admits, from the
# configured apt sources. apt alone would take the newest Dannan of all, past
# the range this tree is built for, and an older commit would stop building
# the day a new Dannan minor reached the repository.
set -eu

control=${1:-debian/control}
low=$(sed -nE 's/^ libdannan-dev \(>= ([^)]+)\),?$/\1/p' "$control" | head -n 1)
high=$(sed -nE 's/^ libdannan-dev \(<< ([^)]+)\),?$/\1/p' "$control" | head -n 1)
test -n "$low" && test -n "$high"
dannan=$(apt-cache madison libdannan-dev | awk '{print $3}' | while read -r v; do
  if dpkg --compare-versions "$v" ge "$low" && dpkg --compare-versions "$v" lt "$high"; then echo "$v"; fi
done | sort -V | tail -n 1)
if [ -z "$dannan" ]; then
  echo "no libdannan-dev in [$low, $high) in the apt sources" >&2
  exit 1
fi
echo "Dannan $dannan, for >= $low and << $high"
apt-get install -y --no-install-recommends "libdannan-dev=$dannan"
