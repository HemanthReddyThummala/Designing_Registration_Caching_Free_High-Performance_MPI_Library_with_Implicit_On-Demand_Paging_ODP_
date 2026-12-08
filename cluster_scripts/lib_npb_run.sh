# lib_npb_run.sh - shared NPB runner for the ODP-patched MVAPICH2 (sourced by
# the 1x_npb_*.pbs jobs, POSIX sh). The job sets, before sourcing:
#   RESULTS_NAME  results folder prefix (odp_results/<name>_<JOBID>)
#   NP PPN        MPI processes and processes per node. PPN may be empty
#                 (PPN=""): then -ppn is not passed and hydra places ranks as
#                 PBS_NODEFILE lists them (select ...:mpiprocs=N per host),
#                 used for uneven placements such as 128 ranks on 7 nodes (D-040)
#   PLACEMENT_EXPECT  optional, e.g. "compute00:19 compute01:19 compute02:18":
#                 before any measurement, a start-up/placement gate launches
#                 NP x hostname and NP x osu_init (Pin-down) with a timeout and
#                 stops the job if the launch hangs or the per-host rank counts
#                 differ (D-038/D-040)
#   CLASS BMS     NPB class and benchmark list
#   VARIANTS      variant names <scheme>[_pf<N>][_rnr<N>][_mpl][_mma][_fin][_nvp] (see job 11)
#   REPS          repetitions per (variant, benchmark)
#   KIND          npb (default) or graph500: then BMS is a list of SCALEs and
#                 the program is graph500_reference_bfs SCALE ${EDGEFACTOR:-16}
#                 (official Graph500 3.0.0 BFS with its built-in validation)
#                 or awp: BMS is a list of grid sizes N (N x N x N points,
#                 PX x PY = AWP_PX x AWP_PY ranks, AWP_STEPS time steps) of
#                 AWP-ODC-OS (CPU) with one explosive point source. Correctness:
#                 the per-step velocity record (CHKP) must be byte-identical to
#                 the one of the first variant (the code is deterministic).
# Per run it prints: exit code, NPB time, verification, and the per-process
# MV2_ODP_STATS summed over all processes (pinned MB, registrations, ZSR sends)
# plus node ODP counters summed over the distinct nodes.
set -u
# no core files: a crash of 64 ranks wrote 4.6 GB into the results folder on a
# 99 %-full /home (job 35265). Local shell + MVAPICH2's own limit for all ranks.
ulimit -c 0 2>/dev/null
DEFAULT_REPO=/home/student4/BT2024105/Designing_Registration_Caching_Free_High-Performance_MPI_Library_with_Implicit_On-Demand_Paging_ODP_
MPI=/home/student4/BT2024105/mpi_work/install
NPB=/home/student4/BT2024105/mpi_work/npb/bin
G500=/home/student4/BT2024105/mpi_work/graph500/bin/graph500_reference_bfs
AWP=/home/student4/BT2024105/mpi_work/awp/bin/pmcl3d
KIND=${KIND:-npb}
REPO_ROOT=""
for cand in "${PBS_O_WORKDIR:-}" "$DEFAULT_REPO"; do
    if [ -n "$cand" ] && [ -f "$cand/cluster_scripts/lib_pair.sh" ] && [ -d "$cand/mpi" ]; then
        REPO_ROOT=$(cd "$cand" && pwd -P); break
    fi
done
[ -n "$REPO_ROOT" ] || { echo "ERROR: repository not found"; exit 1; }
cd "$REPO_ROOT" || exit 1
echo "===== job start $(date) on $(hostname); id=$(id -un); repo=$REPO_ROOT"
. "$REPO_ROOT/cluster_scripts/lib_pair.sh" || exit 1
results_init "$RESULTS_NAME" || exit 1
start_job_log
echo "nodes: $(sort -u "$PBS_NODEFILE" | tr '\n' ' ')"
node_sharing_check
[ -x "$MPI/bin/mpiexec" ] || { echo "STOPPING: $MPI/bin/mpiexec not found"; exit 1; }
if [ "$KIND" = graph500 ]; then
    [ -x "$G500" ] || { echo "STOPPING: $G500 not found"; exit 1; }
elif [ "$KIND" = awp ]; then
    [ -x "$AWP" ] || { echo "STOPPING: $AWP not found"; exit 1; }
    # AWP uses thread 0 as manager and OMP_NUM_THREADS-1 compute threads (job
    # 35268: 1 thread = nothing computed) -> 2 threads per rank, no core
    # binding by MVAPICH2 (it would put both threads on one core)
    export OMP_NUM_THREADS=${AWP_OMP:-2}
    EXTRA_ENV="${EXTRA_ENV:-} OMP_NUM_THREADS=${AWP_OMP:-2} MV2_ENABLE_AFFINITY=0"
else
    [ -d "$NPB" ] || { echo "STOPPING: NPB binaries not found in $NPB"; exit 1; }
fi
export PATH="$MPI/bin:$PATH"
export LD_LIBRARY_PATH="$MPI/lib:${LD_LIBRARY_PATH:-}"
mpiexec -info 2>&1 | grep -i -E "Launchers available" | tee "$OUT/hydra_info.txt"
grep -q -w pbs "$OUT/hydra_info.txt" || { echo "STOPPING: no PBS launcher"; exit 1; }
# start-up / placement gate (only if PLACEMENT_EXPECT is set)
if [ -n "${PLACEMENT_EXPECT:-}" ]; then
    echo "===== gate: placement + MPI start-up, expect: $PLACEMENT_EXPECT"
    # shellcheck disable=SC2086
    timeout "${GATE_TIMEOUT:-180}" mpiexec -launcher pbs -n "$NP" ${PPN:+-ppn $PPN} hostname > "$OUT/gate_hostname.txt" 2>&1
    _grc=$?
    _got=$(sed 's/\..*//' "$OUT/gate_hostname.txt" | grep -E '^compute[0-9]+$' | sort | uniq -c | awk '{ printf "%s:%s ", $2, $1 }' | sed 's/ $//')
    _exp=$(echo "$PLACEMENT_EXPECT" | tr ' ' '\n' | sort | tr '\n' ' ' | sed 's/ $//')
    echo "gate hostname: rc=$_grc got=[$_got] expected=[$_exp]" | tee -a "$OUT/gate.txt"
    [ "$_grc" = 0 ] && [ "$_got" = "$_exp" ] || { echo "STOPPING: placement gate failed (see gate_hostname.txt)"; exit 1; }
    _osu="$MPI/libexec/osu-micro-benchmarks/mpi/startup/osu_init"
    if [ -x "$_osu" ]; then
        # shellcheck disable=SC2086
        timeout "${GATE_TIMEOUT:-180}" mpiexec -launcher pbs -n "$NP" ${PPN:+-ppn $PPN} -genv MV2_ODP_MODE pin \
            -genv MV2_USE_RDMA_FAST_PATH 0 -genv MV2_USE_SRQ 0 -genv MV2_USE_RDMA_CM 0 -genv MV2_SHOW_CPU_BINDING 1 "$_osu" > "$OUT/gate_osu_init.txt" 2>&1
        _grc=$?
        echo "gate osu_init (Pin-down, $NP ranks): rc=$_grc" | tee -a "$OUT/gate.txt"
        [ "$_grc" = 0 ] || { echo "STOPPING: MPI start-up gate failed (see gate_osu_init.txt)"; exit 1; }
    fi
fi
echo "KIND=$KIND NP=$NP PPN=$PPN CLASS=${CLASS:-} BMS=$BMS REPS=$REPS EAGER16=${EAGER16:-1} EXTRA_ENV=${EXTRA_ENV:-}" | tee "$OUT/variants.txt"

# EAGER16=1 (default): paper protocol split, eager <= 16 KB (D-032)
if [ "${EAGER16:-1}" = 1 ]; then _e16=" MV2_IBA_EAGER_THRESHOLD=16384 MV2_VBUF_TOTAL_SIZE=16384"; else _e16=""; fi
COMMON="MV2_DEBUG_CORESIZE=0 MV2_USE_RDMA_FAST_PATH=0 MV2_USE_SRQ=0 MV2_ODP_STATS=1 MV2_SHOW_ENV_INFO=0 MV2_SUPPRESS_JOB_STARTUP_PERFORMANCE_WARNING=1 MV2_USE_RDMA_CM=0 MV2_USE_ZCOPY_BCAST=0 MV2_USE_ZCOPY_REDUCE=0$_e16 ${EXTRA_ENV:-}"

variant_env() {   # variant_env <name> -> sets ENV, returns 1 if unknown
    case $1 in
        pin*)      ENV="MV2_ODP_MODE=pin MV2_RNDV_PROTOCOL=RPUT" ;;
        explicit*) ENV="MV2_ODP_MODE=explicit MV2_RNDV_PROTOCOL=RPUT" ;;
        basic*)    ENV="MV2_ODP_MODE=implicit MV2_RNDV_PROTOCOL=R3" ;;
        optimal*)  ENV="MV2_ODP_MODE=implicit MV2_RNDV_PROTOCOL=RPUT MV2_ODP_ZSR=1" ;;
        *) return 1 ;;
    esac
    for tok in $(echo "$1" | tr '_' ' '); do
        case $tok in
            pf[0-9])   ENV="$ENV MV2_ODP_ZSR_PREFETCH=${tok#pf}" ;;
            rnr[0-9]*) ENV="$ENV MV2_DEFAULT_MIN_RNR_TIMER=${tok#rnr}" ;;
            mpl)       ENV="$ENV MV2_ODP_MEMPOLICY=local" ;;
            fin)       ENV="$ENV MV2_ODP_ZSR_FIN=1" ;;
            nvp)       ENV="$ENV MV2_ODP_PREFETCH=0" ;;
            zl)        ENV="$ENV MV2_ODP_ZSR_LEAN=1" ;;
            zt)        ENV="$ENV MV2_ODP_ZSR_TIMING=1" ;;
            mma)       ENV="$ENV MALLOC_MMAP_MAX_=0 MALLOC_TRIM_THRESHOLD_=-1" ;;
        esac
    done
    return 0
}

npb_run() {   # npb_run <tag> <env...> -- <program>
    _tag=$1; shift
    _envs=""
    while [ "$1" != "--" ]; do _envs="$_envs -genv ${1%%=*} ${1#*=}"; shift; done
    shift
    echo "[$(date +%T)] $_tag"
    # shellcheck disable=SC2086
    timeout "${NPB_TIMEOUT:-1200}" mpiexec -launcher pbs -n "$NP" ${PPN:+-ppn $PPN} $_envs "$@" > "$OUT/$_tag.txt" 2>&1
    _rc=$?
    _ver=FAILED
    if [ "$KIND" = awp ]; then
        # CHKP (written by rank 0 into the run directory = current directory)
        _md5=$(md5sum output_ckp/CHKP 2>/dev/null | cut -c1-32)
        cat output_ckp/CHKP > "$OUT/$_tag.chkp" 2>/dev/null   # new file: umask-readable (cp keeps AWP's 0600)
        _nz=$(awk -F'\t' 'NF >= 4 && ($2 + 0 != 0 || $3 + 0 != 0 || $4 + 0 != 0) { n++ } END { print n + 0 }' output_ckp/CHKP 2>/dev/null)
        [ -n "${AWP_REF_MD5:-}" ] || AWP_REF_MD5=$_md5
        [ "$_rc" = 0 ] && [ -n "$_md5" ] && [ "${_nz:-0}" -gt 0 ] && [ "$_md5" = "$AWP_REF_MD5" ] && _ver=SUCCESSFUL
        printf '   exit=%s time_per_step=%s mpi_time_per_step=%s chkp_md5=%s ref_md5=%s nonzero_steps=%s verification=%s\n' "$_rc" \
            "$(grep -h 'Final time per timestep' "$OUT/$_tag.txt" | sed 's/.*timestep: *\([^;]*\);.*/\1/')" \
            "$(grep -h 'Final time per timestep' "$OUT/$_tag.txt" | sed 's/.*MPI time: *//')" \
            "$_md5" "$AWP_REF_MD5" "$_nz" "$_ver"
    elif [ "$KIND" = graph500 ]; then
        # official validation runs after every BFS; results are printed only
        # if all BFS roots validated ("No results printed for invalid run")
        grep -q "harmonic_mean_TEPS" "$OUT/$_tag.txt" && ! grep -q -E "Validation failed|No results printed" "$OUT/$_tag.txt" && _ver=SUCCESSFUL
        printf '   exit=%s bfs_mean_time=%s bfs_hmean_TEPS=%s construction=%s verification=%s\n' "$_rc" \
            "$(grep -h 'bfs  mean_time:' "$OUT/$_tag.txt" | awk '{print $NF}')" \
            "$(grep -h 'bfs  harmonic_mean_TEPS' "$OUT/$_tag.txt" | awk '{print $NF}')" \
            "$(grep -h '^construction_time:' "$OUT/$_tag.txt" | tail -1 | awk '{print $2}')" "$_ver"
    else
        grep -q -E "Verification *= *SUCCESSFUL" "$OUT/$_tag.txt" && _ver=SUCCESSFUL
        printf '   exit=%s time=%s verification=%s\n' "$_rc" \
            "$(grep -h 'Time in seconds' "$OUT/$_tag.txt" | awk '{print $NF}')" "$_ver"
    fi
    grep -h "^MV2_ODP_STATS" "$OUT/$_tag.txt" | awk '
        { for (i = 2; i <= NF; i++) { split($i, a, "=");
              if (a[1] == "host") h = a[2];
              if (a[1] == "pinned_bytes_peak") p += a[2];
              if (a[1] == "vmpin_kb_peak") v += a[2];
              if (a[1] == "real_registrations") r += a[2];
              if (a[1] == "zsr_sends") z += a[2];
              if (a[1] ~ /^node_num_(page_faults|invalidations)$/ && !((h, a[1]) in seen)) { seen[h, a[1]] = 1; c[a[1]] += a[2] } }
          n++ }
        END { printf "   procs=%d sum_pinned_MB=%.1f sum_vmpin_MB=%.1f sum_registrations=%d sum_zsr_sends=%d node_faults=%d node_invalidations=%d\n",
                     n, p / 1048576, v / 1024, r, z, c["node_num_page_faults"], c["node_num_invalidations"] }'
}

for rep in $(seq 1 "$REPS"); do
    for v in $VARIANTS; do
        variant_env "$v" || { echo "unknown variant $v"; continue; }
        echo "== $v : $ENV" >> "$OUT/variants.txt"
        for bm in $BMS; do
            if [ "$KIND" = awp ]; then
                # fresh run directory per run; explosive source (xx=yy=zz,
                # Gaussian moment rate over AWP_NST steps) 5 points from the
                # CHKP record point (ND, ND, near the surface) -> non-zero record
                _rd="$OUT/awprun_${bm}_${v}_r$rep"; rm -rf "$_rd"; mkdir -p "$_rd/output_ckp" "$_rd/output_sfc" "$_rd/input"
                # every rank reads its mesh file input/media.<rank> even with
                # MEDIASTART=0 (homogeneous medium, values hard-coded; the file
                # contents are not used) -> sparse zero files (no disk blocks),
                # sized generously: 3 floats x (local grid + 16 ghost) points x 2
                _msz=$(( 3 * 4 * (bm / ${AWP_PX:-8} + 16) * (bm / ${AWP_PY:-8} + 16) * (bm + 16) * 2 ))
                _r=0; while [ "$_r" -lt "$NP" ]; do truncate -s "$_msz" "$_rd/input/media.$_r"; _r=$((_r + 1)); done
                awk -v n="${AWP_NST:-50}" 'BEGIN { print 25, 25, 25;
                    for (i = 0; i < n; i++) { a = 1e15 * exp(-((i - 15) / 5) ^ 2); printf "%e %e %e 0 0 0\n", a, a, a } }' > "$_rd/source.txt"
                _tmax=$(awk -v s="${AWP_STEPS:-100}" 'BEGIN { printf "%.4f", (s - 1) * 0.01 }')
                eval "AWP_REF_MD5=\${AWP_REF_$bm:-}"
                cd "$_rd" || exit 1
                # shellcheck disable=SC2086
                npb_run "awp_n${bm}_${v}_r$rep" $COMMON $ENV -- "$AWP" --NX "$bm" --NY "$bm" --NZ "$bm" \
                    --PX "${AWP_PX:-8}" --PY "${AWP_PY:-8}" --TMAX "$_tmax" --DT 0.01 --DH 200 \
                    --NSRC 1 --NST "${AWP_NST:-50}" --READ_STEP "${AWP_NST:-50}" --IFAULT 0 --MEDIASTART 0 \
                    --NTISKP 1 --WRITE_STEP 10 --INSRC source.txt --INVEL input/media --OUT output_sfc --CHKFILE output_ckp/CHKP
                eval "AWP_REF_$bm=\$AWP_REF_MD5"
                rm -rf "$_rd/input"    # sparse placeholders, no longer needed
                cd "$REPO_ROOT" || exit 1
                continue
            fi
            if [ "$KIND" = graph500 ]; then
                # shellcheck disable=SC2086
                npb_run "g500_s${bm}_e${EDGEFACTOR:-16}_${v}_r$rep" $COMMON $ENV -- "$G500" "$bm" "${EDGEFACTOR:-16}"
                continue
            fi
            x="$NPB/$bm.$CLASS.x"
            [ -x "$x" ] || { echo "   missing $x"; continue; }
            # shellcheck disable=SC2086
            npb_run "${bm}_${CLASS}_${v}_r$rep" $COMMON $ENV -- "$x"
        done
    done
done
echo "===== DONE $(date) ====="
echo "Results folder: $OUT"
