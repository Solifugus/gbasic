#!/usr/bin/env bash
# Run the gate in a WORKTREE, so it stops owning the tree you are working in.
#
# Matthew, 2027-01-01: "the gates are so long with gBASIC that it's become
# difficult to continue work". The length is not the whole problem -- the gate
# also holds the tree still for its entire run, because it builds there and
# several suites `make clean`. A gate in a worktree of the same commit tests
# exactly what a gate in the tree tests, and leaves the tree editable.
#
# The stamps are what make this safe: tests/run_all.sh writes them into the
# SHARED git dir (`--git-common-dir`, fixed the same day -- `--git-dir` answers
# .git/worktrees/<name> in a linked worktree, so the stamp landed where the
# main tree could not see it), and they name the COMMIT that passed. So work
# may continue during the gate and push_ready still refuses until whatever you
# went on to write has itself been gated.
#
#   tools/gate.sh              both lanes (the full gate: what authorizes a push)
#   tools/gate.sh lane1        one lane
#   tools/gate.sh lane2        one lane, GBASIC_COMPILE=all
#   tools/gate.sh --both-at-once   both lanes CONCURRENTLY, in two worktrees
#
# --both-at-once is an EXPERIMENT, not the default: a dozen suites assert wall
# bounds or ratios, and two lanes at once halve the cores each has. Its result
# is only evidence once its verdicts have been compared against a sequential
# run of the same commit.
set -u
cd "$(dirname "$0")/.."
root="$PWD"
mode="${1:-full}"

case "$mode" in
  full|lane1|lane2|--both-at-once) ;;
  *) printf 'usage: tools/gate.sh [full|lane1|lane2|--both-at-once]\n'; exit 2 ;;
esac

head="$(git rev-parse HEAD)" || exit 2
short="$(printf '%s' "$head" | cut -c1-10)"

# A DIRTY TREE IS REFUSED AT THE START, and only at the start. The gate tests a
# commit; with uncommitted work in the tree it would pass on something that is
# not what you have, which reads like a green gate for your edits. Going dirty
# DURING the run is expected and fine -- that is the point -- and push_ready
# catches it afterwards.
dirty="$(git status --porcelain | grep -v '__pycache__/decode_v3\.cpython' || true)"
if [ -n "$dirty" ]; then
    printf 'NO   the tree has uncommitted changes; the gate would test %s, not what you have:\n' "$short"
    printf '%s\n' "$dirty" | head -10 | sed 's/^/       /'
    exit 1
fi

# A FRESH WORKTREE COVERS SLIGHTLY LESS, once: a suite that caches a download
# in a git-ignored directory finds nothing there. Measured 2027-01-01 --
# run_vscode_extension skipped in both lanes of the first worktree gate
# (@vscode/test-electron downloads VS Code into
# editors/vscode/gbasic/.vscode-test, which is ignored and so absent from a new
# worktree) where a gate in the tree ran it. The worktree is REUSED on later
# runs, so the cache is there from the second gate onwards; the first gate in a
# new worktree is the one to read carefully. `git clean -fd` deliberately omits
# -x for this reason: removing ignored files would make every gate the first one.
prepare() {   # $1 = worktree path
    local wt="$1"
    if [ -d "$wt/.git" ] || [ -f "$wt/.git" ]; then
        git -C "$wt" checkout -f --detach "$head" >/dev/null 2>&1 || {
            printf 'NO   could not point %s at %s\n' "$wt" "$short"; return 1; }
        git -C "$wt" clean -fd >/dev/null 2>&1 || true
    else
        git worktree add --detach "$wt" "$head" >/dev/null 2>&1 || {
            printf 'NO   could not create the worktree %s\n' "$wt"; return 1; }
    fi
    printf '     worktree %s at %s\n' "$wt" "$short"
}

run_lane() {  # $1 = lane1|lane2, $2 = worktree, $3 = log
    local lane="$1" wt="$2" log="$3" env=""
    [ "$lane" = lane2 ] && env="GBASIC_COMPILE=all"
    ( cd "$wt" && env $env systemd-inhibit --what=sleep:handle-lid-switch \
        ./tests/run_all.sh ) > "$log" 2>&1
}

logdir="${GATE_LOG_DIR:-$root/../gbasic-gate-logs}"
mkdir -p "$logdir"

case "$mode" in
  lane1|lane2)
      wt="$root/../gbasic-gate"
      prepare "$wt" || exit 1
      log="$logdir/$mode-$short.log"
      printf '     %s running; log %s\n' "$mode" "$log"
      run_lane "$mode" "$wt" "$log"; rc=$?
      tail -4 "$log"
      exit $rc
      ;;
  full)
      wt="$root/../gbasic-gate"
      prepare "$wt" || exit 1
      for lane in lane1 lane2; do
          log="$logdir/$lane-$short.log"
          printf '     %s running; log %s\n' "$lane" "$log"
          run_lane "$lane" "$wt" "$log" || { tail -6 "$log"; exit 1; }
          tail -3 "$log"
      done
      ;;
  --both-at-once)
      # TWO worktrees, because one tree cannot hold two builds: lane 2's
      # suites `make clean` under lane 1's feet.
      w1="$root/../gbasic-gate"; w2="$root/../gbasic-gate-b"
      prepare "$w1" || exit 1
      prepare "$w2" || exit 1
      l1="$logdir/lane1-$short-concurrent.log"; l2="$logdir/lane2-$short-concurrent.log"
      printf '     both lanes at once; logs %s and %s\n' "$l1" "$l2"
      run_lane lane1 "$w1" "$l1" & p1=$!
      run_lane lane2 "$w2" "$l2" & p2=$!
      wait $p1; r1=$?
      wait $p2; r2=$?
      tail -3 "$l1"; tail -3 "$l2"
      [ $r1 -eq 0 ] && [ $r2 -eq 0 ] || exit 1
      ;;
esac

printf -- '-- push readiness --\n'
exec tools/push_ready.sh
