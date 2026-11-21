#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# CI: fetch the three AC79 SDK files the package needs (uboot.boot, cfg_tool.bin, cfg/eq_cfg_hw.bin)
# from JieLi's repository or a mirror. Any source is fine: every file is checked against the
# SHA-256 of AC79NN_SDK_V1.2.1, so only the exact bytes are accepted.   tools/ci_fetch_sdk.sh DEST
set -u
DEST="${1:-$HOME/.jieli/ac79-sdk}"
REV=d179b4484759423312073f5fbb232501aa491047
declare -A SHA=(
  [cpu/wl82/tools/uboot.boot]=4e3b4c220dc96641cb5a723f41e68ce41d5261ae9434bb33fbd7f2c59976ded4
  [cpu/wl82/tools/cfg_tool.bin]=276579954f076886a6a7694f65dc71c034a63a2c204b76749065c0ac7b010d1b
  [cpu/wl82/tools/cfg/eq_cfg_hw.bin]=41167491bffed4651750719c973d2758adeb9021a5670d02d6a53c85ed80ea7d
)
MIRRORS=(
  https://github.com/Jieli-Tech/fw-AC79_AIoT_SDK
  https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK
  https://github.com/amitv87/fw-AC79_AIoT_SDK
  https://github.com/msr002/fw-AC79_AIoT_SDK
  https://github.com/sqtech-ai/fw-AC79_AIoT_SDK
  https://github.com/HQWYFHJQ/fw-AC79_AIoT_SDK
  https://github.com/ComputingPlay/fw-AC79_AIoT_SDK
  https://github.com/MrUglyHandsome/fw-AC79_AIoT_SDK_v1.2.0
  https://github.com/jeffreywugz/fw-AC79_AIoT_SDK
)
ok() { for f in "${!SHA[@]}"; do echo "${SHA[$f]}  $DEST/$f" | sha256sum -c --quiet - 2>/dev/null || return 1; done; }
export GIT_TERMINAL_PROMPT=0
ok && { echo "SDK files already in $DEST"; exit 0; }
for url in "${MIRRORS[@]}"; do
  for ref in "$REV" HEAD; do
    rm -rf "$DEST"; mkdir -p "$DEST"; cd "$DEST" || exit 1
    git init -q . && git sparse-checkout init --no-cone && git sparse-checkout set /LICENSE /cpu/wl82/tools/
    if timeout 600 git fetch -q --depth 1 --filter=blob:none "$url" "$ref" 2>/dev/null && git checkout -q FETCH_HEAD 2>/dev/null && ok; then
      echo "AC79 SDK files from $url ($ref), checksums match V1.2.1"; exit 0
    fi
    echo "  $url ($ref): not usable"
  done
done
echo "no source had the V1.2.1 SDK files" >&2; exit 1
