#!/bin/bash
# The behaviour gate of a modernization batch (docs/MODERNIZATION.md, "Gate").
#
#   tools/modernize/gate.sh BUILD_DIR [SAMPLE] [FAMILIES...]
#
# Builds BUILD_DIR (warnings are errors), runs ctest (the 4-minute fade test excluded: picture
# only), replays the behaviour corpus, compares the 34 reference scenarios (run_all.py) and
# sweeps every SAMPLE-th generated scenario (default 20), or all of FAMILIES when given with
# SAMPLE 1. Needs PRE2_GAME_DATA and the reference tracer: in a second checkout (git worktree)
# set PRE2_HT_BUILD to the first checkout's build folder; GATE_WORK names this run's work folder.
# Prints one summary line per stage; any line not saying "ok" is a failure to investigate.
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
cd "$ROOT"
# The machine environment (compiler, cmake, PRE2_GAME_DATA): PRE2_ENV, else tools/dev/env.sh.
E=${PRE2_ENV:-$ROOT/tools/dev/env.sh}; [ -f "$E" ] && source "$E"
B=${1:?build dir}; S=${2:-20}; shift; [ $# -gt 0 ] && shift; FAM=("$@")
EXE=$(cd "$B" && pwd -W 2>/dev/null || pwd)/tools/headless/pre2-headless
[ -f "$EXE.exe" ] && EXE="$EXE.exe"
REFB=${PRE2_HT_BUILD:-$ROOT/build}
W=${GATE_WORK:-$ROOT/build/gate}; mkdir -p "$W"
export PRE2_HT_BUILD=$REFB PRE2_HT_WORK=$W/ht PRE2_REF_EXE=$REFB/verification/verification/pre2-ref-trace.exe
echo "== build $B"
if ! cmake --build "$B" -j "${GATE_JOBS:-8}" > "$W/build.log" 2>&1; then grep -E "error|warning" "$W/build.log" | head -30; echo "build FAILED"; exit 1; fi
echo "build ok"
echo "== ctest"
ctest --test-dir "$B" -j "${GATE_JOBS:-8}" -E render_fades > "$W/ctest.log" 2>&1
grep -E "tests passed|tests failed|\(Failed\)|\*\*\*" "$W/ctest.log" | head -12
echo "== reference scenarios (run_all.py)"
python tools/headless/run_all.py --exe "$EXE" > "$W/run_all.log" 2>&1
p=$(grep -cE " PASS " "$W/run_all.log"); echo "$p of 34 pass"; grep -E " FAIL|Traceback|Error" "$W/run_all.log" | head -10
echo "== generated scenarios"
args=(--sample "$S" --work "$W/sweep" --jobs "${GATE_JOBS:-8}")
[ ${#FAM[@]} -gt 0 ] && args+=(--family "${FAM[@]}")
PRE2_HEADLESS_EXE="$EXE" python verification/behaviour/discover.py "${args[@]}" > "$W/sweep.log" 2>&1
tail -1 "$W/sweep.log"; grep -E "not equal|known" "$W/sweep.log" | grep -v " 0 not equal" | head -10
