#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# CI: fetch the parts of the JieLi AC79 SDK the Bluetooth build links (tools/ble_libs.py: the BT libraries, their
# headers and two config sources), at the commit Hortator and ORBIT pin (AC79NN_SDK V1.2.13, gitee). Only the
# needed folders are checked out; tools/ble_libs.py checks every library's SHA-256 before the build uses it.
#   tools/ci_fetch_bt_sdk.sh DEST
set -eu
DEST="${1:-$HOME/.jieli/ac79-bt-sdk}"
REV=64afb30b805af5f5d3c2e6471e970c3fd0ba40ad
URL=https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK
export GIT_TERMINAL_PROMPT=0
if [ -f "$DEST/cpu/wl82/liba/btstack.a" ] && [ "$(git -C "$DEST" rev-parse HEAD 2>/dev/null)" = "$REV" ]; then
  echo "BT SDK already in $DEST"; exit 0
fi
rm -rf "$DEST"
git init -q "$DEST"
cd "$DEST"
git remote add origin "$URL"
git config core.sparseCheckout true
git sparse-checkout set --no-cone /cpu/wl82/liba/ /include_lib/ /apps/common/config/ /apps/common/include/ \
  /apps/common/ble/include/
for i in 1 2 3; do
  git fetch -q --depth 1 --filter=blob:none origin "$REV" && break
  echo "fetch failed, retry $i"; sleep 10
done
git checkout -q FETCH_HEAD
echo "BT SDK at $REV in $DEST"
