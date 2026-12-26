# tools/verification/batch_control.sh: sourced by window.sh and baseline.sh. A timed batch is voided by what the
# machine did while it ran, and only that batch runs again (006/05 R9, as charge_measure.py voids its own): a sample of
# the load past 10, taken every 10 s and at both ends, or a control away from the other batches'. The control is the C++
# reference of one kernel, whose code no cut of ours changes: `passed`, 0.2% apart over fifteen launches of three
# runners in a quiet window (2026-12-25), where the references of `states` and `pushed` were 37% and 23% apart.
# The batches kept are the largest group whose controls lie within 5% of each other, no batch above another: judged
# against the first clean one, an odd first batch voided every good one after it (2026-12-26: 12.81 ms, then 12.01 three
# times). Between two groups of one size the one with the quicker control is kept, since load only slows. The control
# alone decides, never a kernel's figure, and every control stays in the count, so a batch left out by two is kept again
# once a third agrees with it.
#   batch_begin <file>                           the samples go to <file>
#   batch_end <file> <output>                    BATCH_VOID says why the batch is void by itself, or is empty; BATCH_MS
#                                                is its control's figure, from <output>
#   batch_agree <controls>                       <controls> holds a line a batch, `<name> <its control's figure>`, in
#                                                the order they ran. BATCH_KEPT names those kept, BATCH_LEFT counts
#                                                those left out, and BATCH_SAYS names them with their figures and the
#                                                group's
#   batch_lost <file> <output>                   whether the batch is void already, by a sample past 10 or by <output>,
#                                                whose runner waited its whole 300 s for a quiet machine: it stops there
#   batch_quiet [<end>]                          waits for a load under 8, a minute at most: a load that stays voids the
#                                                next batch too, so a machine never quiet ends the run. With <end>, in
#                                                seconds since 1970: a load under 3, the runner's own bound, or <end>
# BATCH_BUSY is 1 after a batch that the load alone voided, else empty.
# BATCH_LOADS names a stand-in for the reading of the load and BATCH_APART the seconds between two, for a self-test.
BATCH_CONTROL=passed
BATCH_VOID=""
BATCH_BUSY=""
BATCH_MS=""
BATCH_KEPT=""
BATCH_LEFT=0
BATCH_SAYS=""
_batch_sampler=""
_batch_waited=""
_batch_load() {
    if [ -n "${BATCH_LOADS:-}" ]; then "$BATCH_LOADS"; else sysctl -n vm.loadavg | awk '{print $2}'; fi
}
batch_begin() {
    _batch_waited=""
    _batch_load > "$1"
    # It ends with the script that began it, however that ends.
    (while kill -0 $$ 2>/dev/null; do sleep "${BATCH_APART:-10}"; _batch_load >> "$1"; done) > /dev/null 2>&1 < /dev/null &
    _batch_sampler=$!
}
batch_lost() {
    _batch_load >> "$1"
    if tr -d '\r' < "$2" 2>/dev/null | grep -q ': waited 300 s for a quiet machine'; then _batch_waited=$(basename "$2" .out); fi
    [ -n "$_batch_waited" ] || awk -v m="$(sort -g "$1" | tail -1)" 'BEGIN {exit !(m > 10)}'
}
batch_end() {
    kill "$_batch_sampler" 2>/dev/null
    wait "$_batch_sampler" 2>/dev/null
    _batch_load >> "$1"
    local most
    BATCH_VOID=""
    BATCH_BUSY=1
    most=$(sort -g "$1" | tail -1)
    if awk -v m="$most" 'BEGIN {exit !(m > 10)}'; then
        BATCH_VOID="a load sample past 10 ($most)"
        return
    fi
    if [ -n "$_batch_waited" ]; then
        BATCH_VOID="$_batch_waited waited 300 s for a quiet machine"
        return
    fi
    BATCH_BUSY=""
    BATCH_MS=$(tr -d '\r' < "$2" 2>/dev/null | sed -nE "s/^.*: $BATCH_CONTROL\([^)]*\): C\+\+ ([0-9.]+)[/ ].*/\1/p" | head -1)
    [ -n "$BATCH_MS" ] || BATCH_VOID="no line of $BATCH_CONTROL, its control, in $(basename "$2")"
}
batch_agree() {
    local said
    said=$(awk '{name[NR] = $1; ms[NR] = $2 + 0}
        END {
            for (i = 1; i <= NR; i++) {
                size = 0
                for (j = 1; j <= NR; j++) size += ms[j] >= ms[i] && ms[j] <= 1.05 * ms[i]
                if (size > best || (size == best && ms[i] < least)) {best = size; least = ms[i]}
            }
            most = least
            for (j = 1; j <= NR; j++) {
                if (ms[j] >= least && ms[j] <= 1.05 * least) {kept = kept " " name[j]; if (ms[j] > most) most = ms[j]}
                else {out++; left = left (left == "" ? "" : ", ") name[j] " " sprintf("%.2f", ms[j])}
            }
            printf "%s\n%d\n", substr(kept, 2), out
            if (out) printf "%s; the control of those kept %.2f to %.2f ms\n", left, least, most
        }' "$1" 2>/dev/null)
    BATCH_KEPT=$(echo "$said" | sed -n 1p)
    BATCH_LEFT=$(echo "$said" | sed -n 2p)
    BATCH_SAYS=$(echo "$said" | sed -n 3p)
}
batch_quiet() {
    local turn
    if [ -n "${1:-}" ]; then
        while awk -v l="$(_batch_load)" 'BEGIN {exit !(l >= 3)}' && [ "$(date +%s)" -lt "$1" ]; do sleep "${BATCH_APART:-10}"; done
        return
    fi
    for turn in 1 2 3 4 5 6; do
        awk -v l="$(_batch_load)" 'BEGIN {exit !(l < 8)}' && return
        sleep "${BATCH_APART:-10}"
    done
}
