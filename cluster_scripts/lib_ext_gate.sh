# lib_ext_gate.sh - shared start-up gates for the extension jobs J2/J3 (sourced, bash).
# Requires: REPO_ROOT, OUT, stop() already defined; lib_pair.sh sourced and results_init done.
MPI_FROZEN=/home/student4/BT2024105/mpi_work/install
MPI_EXT=/home/student4/BT2024105/mpi_work_ext/install
LIBMPI_FROZEN_MD5=576b17f3411046ad5968bd711d72b941

ext_gate_nodes() {   # exactly compute00 + compute01 (whole nodes)
    echo "nodes: $(sort -u "$PBS_NODEFILE" | tr '\n' ' ')"
    node_sharing_check
    case "$(sort -u "$PBS_NODEFILE" | sed 's/\..*//' | tr '\n' ' ')" in
        "compute00 compute01 ") ;;
        *) stop "expected exactly compute00 + compute01" ;;
    esac
}
ext_gate_provenance() {
    _f=$(md5sum "$MPI_FROZEN/lib/libmpi.so.12.1.1" | cut -c1-32)
    [ "$_f" = "$LIBMPI_FROZEN_MD5" ] || stop "frozen libmpi md5 changed ($_f)"
    [ -x "$MPI_EXT/bin/mpiexec" ] || stop "extension install missing: $MPI_EXT"
    _e=$(md5sum "$MPI_EXT/lib/libmpi.so.12.1.1" | cut -c1-32)
    {
        echo "frozen libmpi md5 $_f (expected $LIBMPI_FROZEN_MD5)"
        echo "extension libmpi md5 $_e"; ls -l --time-style=full-iso "$MPI_EXT/lib/libmpi.so.12.1.1"
        _ref=$(sed 's/^ref: //' "$REPO_ROOT/.git/HEAD")
        echo "ext_clone ref $_ref commit: $(cat "$REPO_ROOT/.git/$_ref" 2>/dev/null)"
        echo "working-tree changes (empty = clean):"; git status --porcelain 2>&1
        echo "patch 0001 md5: $(md5sum mpi/patches/0001-odp-registration-modes.patch | cut -c1-32) (expected 52edf434fa0e34ce236abfbd27ee6bea)"
        echo "patch 0011 md5: $(md5sum mpi/patches_ext/0011-ext-e2-startup-calibration.patch | cut -c1-32)"
        echo "PBS job: ${PBS_JOBID:-?}"; cat "$PBS_NODEFILE"
        echo "job script md5 (as run): $(md5sum "$0" 2>/dev/null | cut -c1-32)"
    } | tee "$OUT/provenance.txt"
    cp "$0" "$OUT/job_script_as_run.pbs" 2>/dev/null
}
COMMON="MV2_USE_RDMA_FAST_PATH=0 MV2_USE_SRQ=0 MV2_ODP_STATS=1 MV2_SHOW_ENV_INFO=0 MV2_ENABLE_AFFINITY=0 MV2_SUPPRESS_JOB_STARTUP_PERFORMANCE_WARNING=1 MV2_USE_RDMA_CM=0 MV2_USE_ZCOPY_BCAST=0 MV2_USE_ZCOPY_REDUCE=0 MV2_IBA_EAGER_THRESHOLD=16384 MV2_VBUF_TOTAL_SIZE=16384"
senv() {   # paper settings
    case $1 in
        pin)      ENV="MV2_ODP_MODE=pin MV2_RNDV_PROTOCOL=RPUT" ;;
        explicit) ENV="MV2_ODP_MODE=explicit MV2_RNDV_PROTOCOL=RPUT" ;;
        basic)    ENV="MV2_ODP_MODE=implicit MV2_RNDV_PROTOCOL=R3" ;;
        optimal)  ENV="MV2_ODP_MODE=implicit MV2_RNDV_PROTOCOL=RPUT MV2_ODP_ZSR=1" ;;
        *) stop "unknown scheme $1" ;;
    esac
}
use_install() {   # use_install frozen|ext  -> sets MPIX, PATH, LD_LIBRARY_PATH
    case $1 in frozen) MPIX=$MPI_FROZEN ;; ext) MPIX=$MPI_EXT ;; *) stop "bad install $1" ;; esac
    export PATH="$MPIX/bin:$(echo "$PATH" | tr ':' '\n' | grep -v -e '/mpi_work/install/bin' -e '/mpi_work_ext/install/bin' | paste -sd: -)"
    export LD_LIBRARY_PATH="$MPIX/lib"
}
mrun() {   # mrun <tag> <nranks> <ppn> <env...> -- <program and args>; stops the job on failure
    _tag=$1; _n=$2; _ppn=$3; shift 3
    _envs=""
    while [ "$1" != "--" ]; do _envs="$_envs -genv ${1%%=*} ${1#*=}"; shift; done
    shift
    echo "[$(date +%T)] $_tag"
    # shellcheck disable=SC2086
    timeout 300 "$MPIX/bin/mpiexec" -launcher pbs -n "$_n" -ppn "$_ppn" $_envs "$@" > "$OUT/$_tag.txt" 2>&1
    _rc=$?
    echo "   exit=$_rc $(grep -h -E '^E2_CORRECTNESS|^MPI_ODP_CHECK errors' "$OUT/$_tag.txt")"
    [ "$_rc" = 0 ] || stop "$_tag exit $_rc (see $_tag.txt)"
}
