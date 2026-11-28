#!/bin/sh
#==============================================================================
# lib_pair.sh - helpers used by the PBS jobs (sourced with ".", never run directly).
#
# Our benchmarks are two processes: a SERVER on node A and a CLIENT on node B
# that connects to A over TCP (setup only) and then over InfiniBand.
# Inside a Torque job:
#   - node A = first distinct node in $PBS_NODEFILE (the job script runs there),
#   - node B = second distinct node; the client is started there ONLY with
#     `pbsdsh` (Torque's own task launcher). SSH is deliberately NOT used.
#     If pbsdsh does not work, the job stops with a clear error.
# Every job writes ONLY into its own new folder <results base>/<name>_<JOBID>/
# where <results base> is normally $HOME/odp_results (NOT inside the git
# repository, which the job may not be allowed to write - job 32984).
# Programs are built into <that folder>/bin. The repository is only read.
#
# PORTABILITY (job 32981): the job shell on this cluster runs in POSIX "sh"
# mode, so this file uses POSIX shell only: no process substitution, no
# mapfile, no arrays, no `local`, no $RANDOM, no ${var//a/b}, no `source`.
#==============================================================================

RUN_TIMEOUT=600     # seconds; one benchmark run never takes longer than this

pair_init() {
    # REPO_ROOT is resolved and validated by the job script before loading us;
    # PBS_O_WORKDIR is only a last resort.
    REPO="${REPO_ROOT:-${PBS_O_WORKDIR:-}}"
    if [ -z "$REPO" ] || [ ! -f "$REPO/build.sh" ] || [ ! -d "$REPO/src" ]; then
        echo "ERROR: repository root '$REPO' is not valid (needs build.sh and src/)."
        return 1
    fi
    if [ -z "${PBS_JOBID:-}" ] || [ -z "${PBS_NODEFILE:-}" ] || [ ! -r "${PBS_NODEFILE:-}" ]; then
        echo "ERROR: not inside a PBS job (PBS_JOBID / PBS_NODEFILE unset or unreadable)."
        return 1
    fi
    JOBTAG="${PBS_JOBID%%.*}"

    # ---- where to store results (job 32984: the repository was NOT writable
    # from the job). Results are kept OUTSIDE the git repository, in a shared,
    # writable home folder. Candidates, first writable one wins:
    #   1. RESULTS_BASE given explicitly:  qsub -v REPO_DIR=$PWD,RESULTS_BASE=/path ...
    #   2. $HOME/odp_results                (HOME of the PBS job)
    #   3. <home of the job's account from the passwd database>/odp_results
    # Node-local locations (/tmp, /var/tmp, /dev/shm) are refused: node B must
    # be able to write into the same folder (checked below with pbsdsh).
    _pi_user=$(id -un 2>/dev/null)
    _pi_pwhome=$(getent passwd "$_pi_user" 2>/dev/null | cut -d: -f6)
    RESULTS_BASE_USED=""
    for _pi_b in "${RESULTS_BASE:-}" "${HOME:+$HOME/odp_results}" "${_pi_pwhome:+$_pi_pwhome/odp_results}"; do
        [ -n "$_pi_b" ] || continue
        case "$_pi_b" in
            /tmp|/tmp/*|/var/tmp|/var/tmp/*|/dev/shm|/dev/shm/*)
                echo "output base $_pi_b : rejected (node-local, not visible on node B)"; continue ;;
        esac
        if mkdir -p "$_pi_b" 2>/dev/null && [ -w "$_pi_b" ]; then
            RESULTS_BASE_USED=$_pi_b
            echo "output base $_pi_b : OK (writable)"
            break
        fi
        echo "output base $_pi_b : not writable / cannot be created"
    done
    if [ -z "$RESULTS_BASE_USED" ]; then
        echo "ERROR: no writable shared folder for results (job user: $_pi_user, HOME=${HOME:-<unset>})."
        echo "       Fix: qsub -v REPO_DIR=\$PWD,RESULTS_BASE=<a folder you own on /home> ..."
        return 1
    fi
    OUT="$RESULTS_BASE_USED/$1_$JOBTAG"
    if [ -e "$OUT" ]; then
        echo "ERROR: $OUT already exists - refusing to overwrite earlier results."
        return 1
    fi
    mkdir -p "$OUT" || { echo "ERROR: cannot create $OUT"; return 1; }
    BIN="$OUT/bin"
    echo "RESULTS FOLDER  = $OUT"

    # ---- node selection (job 33086: this cluster's pbsdsh has no -h option;
    # usage is  pbsdsh [-n node_index][-s][-v][-o] -- program [args...] ).
    # $PBS_NODEFILE has one line per allocated slot (ppn), in the same order as
    # the task/node indices pbsdsh -n uses (index = line number - 1).
    #   NODE_A = the node this job script runs on (the server runs here)
    #   NODE_B = host of the FIRST line that belongs to a different node;
    #            NODE_B_INDEX = that line number - 1  (used with pbsdsh -n)
    # The launch test below checks that index really lands on NODE_B.
    LOCAL_SHORT=$(hostname | cut -d. -f1)
    NODE_A=$(awk -v s="$LOCAL_SHORT" '{ n=$1; sub(/\..*/, "", n); if (n == s) { print $1; exit } }' "$PBS_NODEFILE")
    [ -n "$NODE_A" ] || NODE_A=$(hostname)
    NODE_B_LINE=$(awk -v s="$LOCAL_SHORT" '{ n=$1; sub(/\..*/, "", n); if (n != s) { print NR; exit } }' "$PBS_NODEFILE")
    echo "PBS_NODEFILE    = $PBS_NODEFILE  (slots per node below)"
    uniq -c "$PBS_NODEFILE" | sed 's/^/                  /'
    if [ -z "$NODE_B_LINE" ]; then
        echo "ERROR: the job got only one node ($LOCAL_SHORT); two different nodes are required."
        return 1
    fi
    NODE_B=$(sed -n "${NODE_B_LINE}p" "$PBS_NODEFILE")
    NODE_B_INDEX=$(( NODE_B_LINE - 1 ))
    NODE_B_SHORT=$(echo "$NODE_B" | cut -d. -f1)
    echo "job=$PBS_JOBID nodeA=$NODE_A (local) nodeB=$NODE_B (pbsdsh index $NODE_B_INDEX) repo=$REPO out=$OUT"

    # TCP ports for the setup connection: derived from the job number (no $RANDOM
    # in POSIX sh). Each job gets its own block of 100 ports (a job makes < 60
    # runs), so jobs running at the same time do not collide. Range 20000-59999.
    case "$JOBTAG" in
        ''|*[!0-9]*) PORT_NEXT=$(( 20000 + ($$ % 400) * 100 )) ;;
        *)           PORT_NEXT=$(( 20000 + (JOBTAG % 400) * 100 )) ;;
    esac

    # pbsdsh may send task output to the job log, so the test writes to a file
    if ! command -v pbsdsh >/dev/null 2>&1; then
        echo "ERROR: pbsdsh (Torque task launcher) not found on $(hostname). Stopping."
        echo "       This job needs pbsdsh to start the client on the second node; SSH is not used."
        return 1
    fi
    # ---- shared-storage + launcher test: a task started on NODE_B with pbsdsh
    # writes its hostname into the results folder; NODE_A must then see that
    # file and the hostname must be NODE_B (proves index, launcher and storage).
    rm -f "$OUT/.launch_test"
    echo "launch test     : pbsdsh -n $NODE_B_INDEX -s -- /bin/bash -c 'hostname > $OUT/.launch_test'"
    pbsdsh -n "$NODE_B_INDEX" -s -- /bin/bash -c "hostname > '$OUT/.launch_test'" > "$OUT/pbsdsh_test.log" 2>&1
    _pi_rc=$?
    _pi_i=0                                     # allow a few seconds for NFS to show the file
    while [ ! -s "$OUT/.launch_test" ] && [ $_pi_i -lt 10 ]; do sleep 1; _pi_i=$(( _pi_i + 1 )); done
    if [ ! -s "$OUT/.launch_test" ]; then
        echo "ERROR: the test task did not create $OUT/.launch_test (pbsdsh exit code $_pi_rc). Stopping (SSH is not used)."
        echo "       Either pbsdsh could not start a process at index $NODE_B_INDEX ($NODE_B), or that node"
        echo "       cannot see/write the results folder (it must be on shared storage, e.g. /home)."
        echo "       pbsdsh messages:"; cat "$OUT/pbsdsh_test.log"
        return 1
    fi
    _pi_seen=$(head -1 "$OUT/.launch_test")
    if [ "$(echo "$_pi_seen" | cut -d. -f1)" != "$NODE_B_SHORT" ]; then
        echo "ERROR: pbsdsh index $NODE_B_INDEX ran on '$_pi_seen', expected '$NODE_B'. Stopping."
        echo "       (node-index order differs from PBS_NODEFILE order on this cluster)"
        echo "       pbsdsh messages:"; cat "$OUT/pbsdsh_test.log"
        return 1
    fi
    echo "remote launcher : pbsdsh -n $NODE_B_INDEX OK - file written on $_pi_seen, read on $(hostname) in $OUT"
}

next_port() {    # sets PORT to a fresh port number for one run
    PORT=$PORT_NEXT
    PORT_NEXT=$(( PORT_NEXT + 1 ))
}

run_remote() {   # run_remote "<shell command>"  (runs on NODE_B via pbsdsh, waits for it)
    # supported syntax here: pbsdsh [-n node_index][-s][-v][-o] -- program [args...]
    pbsdsh -n "$NODE_B_INDEX" -s -- /bin/bash -c "$1"
}

# stop the local server if it is still running 60 s after the client ended
reap_server() {
    _rs_pid=$1
    _rs_i=0
    while [ $_rs_i -lt 60 ] && kill -0 "$_rs_pid" 2>/dev/null; do
        sleep 1
        _rs_i=$(( _rs_i + 1 ))
    done
    if kill -0 "$_rs_pid" 2>/dev/null; then
        echo "   server still running after client ended -> stopped"
        kill "$_rs_pid" 2>/dev/null
    fi
    wait "$_rs_pid" 2>/dev/null
}

# run_pair <name> <program> "<arguments for both sides>"
#   writes $OUT/<name>.server.txt and $OUT/<name>.client.txt
run_pair() {
    _rp_name=$1
    _rp_prog=$2
    _rp_args=$3
    next_port
    echo "[$(date +%T)] $_rp_name : $_rp_prog $_rp_args (port $PORT)"
    # $_rp_args is intentionally unquoted: it holds several options
    timeout $RUN_TIMEOUT "$BIN/$_rp_prog" $_rp_args -p $PORT > "$OUT/$_rp_name.server.txt" 2>&1 &
    _rp_spid=$!
    sleep 1
    run_remote "cd '$REPO' && timeout $RUN_TIMEOUT '$BIN/$_rp_prog' $_rp_args -p $PORT -c $NODE_A > '$OUT/$_rp_name.client.txt' 2>&1"
    reap_server $_rp_spid
    if grep -q '^DONE' "$OUT/$_rp_name.client.txt" 2>/dev/null && grep -q '^DONE' "$OUT/$_rp_name.server.txt" 2>/dev/null; then
        echo "   ok"
    else
        echo "   PROBLEM - last client lines:"; tail -5 "$OUT/$_rp_name.client.txt" 2>/dev/null
        echo "   last server lines:";          tail -5 "$OUT/$_rp_name.server.txt" 2>/dev/null
    fi
}

# run_pair_cmd <name> "<server command>" "<client command with %SERVER%>"   (for perftest)
run_pair_cmd() {
    _rc_name=$1
    _rc_scmd=$2
    _rc_ccmd=$(printf '%s\n' "$3" | sed "s/%SERVER%/$NODE_A/g")
    echo "[$(date +%T)] $_rc_name"
    timeout 300 /bin/sh -c "$_rc_scmd" > "$OUT/$_rc_name.server.txt" 2>&1 &
    _rc_spid=$!
    sleep 2
    run_remote "timeout 300 $_rc_ccmd > '$OUT/$_rc_name.client.txt' 2>&1"
    reap_server $_rc_spid
}

# start_job_log: copy everything printed from now on into $OUT/job_log.txt
# (POSIX replacement for: exec > >(tee -a "$OUT/job_log.txt") 2>&1)
start_job_log() {
    _jl_fifo="$OUT/.job_log.fifo"
    rm -f "$_jl_fifo"
    if mkfifo "$_jl_fifo" 2>/dev/null; then
        tee -a "$OUT/job_log.txt" < "$_jl_fifo" &
        exec > "$_jl_fifo" 2>&1
        rm -f "$_jl_fifo"          # both ends are open; the name is no longer needed
    else
        echo "WARNING: mkfifo failed - writing job log only to $OUT/job_log.txt"
        exec >> "$OUT/job_log.txt" 2>&1
    fi
}
