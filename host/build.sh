#!/bin/sh
# host simulator build; strict warnings, 32-bit to look like the FM-1 where it matters
set -e
cd "$(dirname "$0")"
SRC="../app/pl_engine.c ../app/pl_gfx.c ../app/pl_data.c ../app/pl_rand.c ../app/pl_seq.c ../app/pl_lab.c ../app/pl_undo.c ../app/pl_store.c ../app/pl_ui.c ../app/pl_draw.c ../app/pl_splash.c ../app/pl_grid.c ../app/pl_main.c"
${CC:-clang} ${CFLAGS:--O2 -g} -std=gnu99 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wshadow -Wdouble-promotion -fno-builtin -DPL_SIM -o sim sim.c $SRC
# the Link build's app (PL_LINK: SYNC LINK on a simulated session): sim_link, for t_link.txt
${CC:-clang} ${CFLAGS:--O2 -g} -std=gnu99 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wshadow -Wdouble-promotion -fno-builtin -DPL_SIM -DPL_LINK -o sim_link sim.c $SRC
