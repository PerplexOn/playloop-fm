#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Build PlayLoop FM for the FM-1: build/playloop.fwsc. Needs JIELI_TOOLCHAIN and AC79_SDK (see BUILDING.md).
set -e
cd "$(dirname "$0")"
exec python3 tools/build.py "$@"
