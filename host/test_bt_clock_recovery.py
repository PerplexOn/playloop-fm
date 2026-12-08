#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Host regression for the actual external-clock estimator in app/pl_seq.c."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("root", nargs="?", type=Path, default=Path(__file__).resolve().parents[1])
parser.add_argument("--baseline", action="store_true", help="expect original BT zero-period stall")
args = parser.parse_args()
s = (args.root / "app/pl_seq.c").read_text()
seq = s[s.index("static struct {\n    uint8_t live;"):s.index("/* the time of the step after this one")]
pre = r'''
#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>
#define PL_POOL
static struct { int sync; } SET;
static struct { int bpm; } S = {120};
static struct { uint32_t next_sample; int playing; } Q;
static float eng_sr(void) { return 44100.0f; }
static void start_here(void) { Q.playing = 1; }
static void seq_stop(void) { Q.playing = 0; }
'''
body = r'''
static void run(int source, unsigned bpm, unsigned zeros, uint32_t start, int lock) {
    memset(&X,0,sizeof X); memset(&Q,0,sizeof Q); SET.sync=source;
    seq_clock_in(0xfa,start);
    assert(Q.playing && Q.next_sample==start);
    for(unsigned i=0;i<zeros;i++) seq_clock_in(0xf8,start);
    if(zeros>=25) assert(X.live && X.k==24 && X.t==0.0f);
    for(unsigned i=1;i<=120;i++) {
        uint32_t offset=(uint32_t)((uint64_t)i*44100u*60u/(24u*bpm));
        seq_clock_in(0xf8,start+offset);
        if(i==1 && zeros>=25 && lock) assert(X.k==1 && X.t>0.0f);
    }
    assert(X.n==zeros+120 && X.lost==0);
    float got=seq_ext_bpm();
    if(lock) {
        assert(X.k==24 && got>bpm-1.0f && got<bpm+1.0f);
        assert(seq_step_samples()==X.t*6.0f);
    } else assert(X.k==24 && X.t==0.0f && got==0.0f);
    seq_clock_in(0xfc,start+200000u);assert(!Q.playing);
    printf("source=%d bpm=%u duplicates=%u acquired=%.2f\n",source,bpm,zeros,got);
}
int main(void) {
    for(unsigned bpm=90;bpm<=120;bpm+=30) {
        run(5,bpm,0,100000u,1);
        run(5,bpm,32,100000u,!BASELINE);
        run(5,bpm,96,0xfffffff0u,!BASELINE);
        run(3,bpm,0,100000u,1);
        run(3,bpm,32,100000u,0); /* this patch intentionally leaves wired MIDI alone */
    }
    puts("PASS: external clock zero-period recovery, normal lock, wrap, transport and wired regression");
}
'''
with tempfile.TemporaryDirectory() as d:
    src=Path(d)/"test.c"; exe=Path(d)/"test"
    src.write_text("#define BASELINE "+str(int(args.baseline))+"\n"+pre+seq+body)
    subprocess.run([os.environ.get("CC","cc"),"-std=c99","-Wall","-Wextra","-Werror",str(src),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
