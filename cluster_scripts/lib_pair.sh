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
# Every job writes ONLY into its own new folder
#   /home/student4/.pbs_route/output/odp_results/<name>_<JOBID>/
# (the qsub wrapper's output area, D-022 - not the git repository, not the job
# account's HOME). Programs are built into <that folder>/bin. The repository is
# only read.
#
# PORTABILITY (job 32981): the job shell on this cluster runs in POSIX "sh"
# mode, so this file uses POSIX shell only: no process substitution, no
# mapfile, no arrays, no `local`, no $RANDOM, no ${var//a/b}, no `source`.
#==============================================================================

RUN_TIMEOUT=600     # seconds; one benchmark run never takes longer than this

#------------------------------------------------------------------------------
# results_init <name> : validate the repository, create the D-022 results folder
#   <wrapper output area>/odp_results/<name>_<JOBID>/ and set REPO, JOBTAG, OUT,
#   BIN. Used directly by single-node jobs; pair_init calls it first.
#------------------------------------------------------------------------------
results_init() {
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

    # ---- where to store results (D-022, 2026-12-01).
    # student4's qsub wrapper submits jobs as student3 and stages the script in
    # /home/student4/.pbs_route/scripts (= PBS_O_WORKDIR). Next to it is the
    # wrapper's own output area /home/student4/.pbs_route/output (drwxrwxrwx,
    # owned by student4), where the job's .out/.err files already land.
    # Results go to   <that output area>/odp_results/<name>_<JOBID>/ :
    #   - writable by the job (student3) without any permission change,
    #   - readable by the student4 login because we create files with umask 022,
    #   - on shared /home, so node B can write there too (checked below),
    #   - never the job account's own HOME (/home/student3 must not be used).
    # If this area is missing or not writable the job STOPS - no fallback.
    umask 022
    RESULTS_BASE_USED=""
    case "${PBS_O_WORKDIR:-}" in
        */.pbs_route/scripts)
            _pi_route="${PBS_O_WORKDIR%/scripts}/output" ;;
        *)
            echo "ERROR: PBS_O_WORKDIR='${PBS_O_WORKDIR:-}' is not the qsub wrapper's staging folder"
            echo "       (expected .../.pbs_route/scripts). Submit with the wrapper: qsub cluster_scripts/<job>.pbs"
            return 1 ;;
    esac
    if [ ! -d "$_pi_route" ] || [ ! -w "$_pi_route" ]; then
        echo "ERROR: wrapper output area $_pi_route is missing or not writable by $(id -un). Stopping."
        ls -ld "$_pi_route" 2>&1
        return 1
    fi
    if mkdir -p "$_pi_route/odp_results" 2>/dev/null && [ -w "$_pi_route/odp_results" ]; then
        RESULTS_BASE_USED="$_pi_route/odp_results"
        echo "output base     = $RESULTS_BASE_USED : OK (writable)"
    else
        echo "ERROR: cannot create/write $_pi_route/odp_results as $(id -un). Stopping."
        ls -ld "$_pi_route/odp_results" 2>&1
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
}

#------------------------------------------------------------------------------
# pair_init <name> : results_init + choose node B + pbsdsh/shared-storage test
#------------------------------------------------------------------------------
pair_init() {
    results_init "$1" || return 1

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
    pbsdsh -n "$NODE_B_INDEX" -s -- /bin/bash -c "umask 022; hostname > '$OUT/.launch_test'" > "$OUT/pbsdsh_test.log" 2>&1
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
    # umask 022: files node B creates must be readable by the student4 login (D-022)
    pbsdsh -n "$NODE_B_INDEX" -s -- /bin/bash -c "umask 022; $1"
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

# node_sharing_check: print, for every node of this job, the PBS jobs running on
# it (read-only pbsnodes query). Our measurement jobs request whole nodes
# (place=scatter:excl; ppn=40 is impossible on the 20-cpu nodes, D-031) so nothing else should appear; if another job id
# shows up, the timings of this job are not trustworthy (see D-031).
node_sharing_check() {
    _me=${PBS_JOBID:-none}
    for _n in $(sort -u "$PBS_NODEFILE"); do
        _jobs=$(/opt/pbs/bin/pbsnodes "${_n%%.*}" 2>/dev/null | grep "jobs =" | tr ',' '\n' | sed -e 's/.*= *//' -e 's/ //g' -e 's#/.*##' | sort -u | tr '\n' ' ')
        _other=$(echo "$_jobs" | tr ' ' '\n' | grep -v -x -F "$_me" | grep -v '^$' | tr '\n' ' ')
        if [ -n "$_other" ]; then echo "NODE SHARING WARNING: $_n also runs: $_other"
        else echo "node $_n: exclusive (jobs: $_jobs)"; fi
    done
}
