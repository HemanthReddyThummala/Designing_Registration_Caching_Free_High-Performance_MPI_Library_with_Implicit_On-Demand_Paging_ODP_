/*
 * mpi_rank_map.c - start-up, placement, binding, library and data check for
 * multi-node runs (A2, job script cluster_scripts/34_npb128_startup.pbs,
 * D-047/D-048). Test program only; it does not change the MPI library and it
 * sets no binding itself - it inspects the binding MVAPICH2 applied.
 *
 * Usage: mpiexec ... mpi_rank_map <expected placement> <expected libmpi path>
 *   expected placement: "compute00:19,compute01:19,compute02:18,..."
 *   expected libmpi:    real path of the validated libmpi.so.12.1.1
 *
 * After MPI_Init (where MVAPICH2 applies its binding) every rank records:
 *   - its allowed CPU mask from sched_getaffinity(0) (the main thread);
 *   - for every CPU in that mask: physical_package_id, core_id and
 *     thread_siblings_list from /sys/devices/system/cpu/cpuN/topology;
 *   - sched_getcpu() (RECORDED ONLY, never used for pass/fail);
 *   - every thread's Cpus_allowed_list from /proc/self/task/<tid>/status
 *     (recorded only; the main-thread mask decides);
 *   - host, local rank/size (MPI_Comm_split_type SHARED) and the real path of
 *     the libmpi mapped into the process (/proc/self/maps).
 * Rank 0 gathers the records and FAILS the run unless:
 *   1. per-host rank counts equal the expected placement, no other host;
 *   2. local_size equals that count on every rank;
 *   3. BOUND: all CPUs in a rank's mask belong to ONE physical core, by two
 *      independent sources: (a) one distinct (package, core_id) pair and
 *      (b) the mask is contained in the sibling list of its first CPU;
 *      topology must be readable for every CPU in the mask;
 *   4. NO CORE SHARING between two ranks of the same host, by three tests:
 *      (a) the masks share no logical CPU, (b) their (package, core_id) sets
 *      are disjoint, (c) neither mask meets the other's sibling union;
 *   5. every rank maps the expected libmpi;
 *   6. data check: MPI_Sendrecv with shifts 1, 19, 37, 64 at 1 B .. 4 MB
 *      into freshly allocated buffers, a 1 MB MPI_Bcast, an MPI_Alltoall and
 *      an MPI_Allreduce, every byte verified; total errors must be 0.
 * Last line: "RANKMAP_RESULT PASS" or "RANKMAP_RESULT FAIL <reasons>";
 * rank 0 exits 1 on FAIL.
 *
 * Build with -DRANKMAP_UNIT_TEST to compile only the record type and the
 * evaluation (no MPI) for tests on synthetic records.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define S 256
#define MAXCPU 256
#define MW (MAXCPU / 64)
#define MAXCORES 64

typedef struct {
    int rank, local_rank, local_size, ncpus, cpu_now, first_cpu, nthreads, nthreads_other_mask;
    int ncores, topo_missing;
    int cores[MAXCORES];               /* distinct package*10000 + core_id in the mask */
    uint64_t mask[MW];                 /* allowed CPUs (main thread) */
    uint64_t sib[MW];                  /* union of thread_siblings_list over the mask */
    uint64_t sib_first[MW];            /* thread_siblings_list of the first CPU */
    long errors;
    char host[64], cpus[S], topo[S], threads[S], lib[S];
} rec_t;

static void bit_set(uint64_t *m, int c) { if (c >= 0 && c < MAXCPU) m[c / 64] |= (uint64_t)1 << (c % 64); }
static int mask_meets(const uint64_t *a, const uint64_t *b)
{
    int w;
    for (w = 0; w < MW; w++) if (a[w] & b[w]) return 1;
    return 0;
}
static int mask_subset(const uint64_t *a, const uint64_t *b)   /* a subset of b */
{
    int w;
    for (w = 0; w < MW; w++) if (a[w] & ~b[w]) return 0;
    return 1;
}
static void parse_list(const char *s, uint64_t *m)   /* "0,20" or "0-3,8" */
{
    while (s && *s) {
        char *e;
        long a = strtol(s, &e, 10), b, c;
        if (e == s) break;
        b = a;
        if (*e == '-') { s = e + 1; b = strtol(s, &e, 10); if (e == s) break; }
        for (c = a; c <= b; c++) bit_set(m, (int)c);
        s = (*e == ',') ? e + 1 : NULL;
    }
}
static void add_reason(char *r, size_t n, const char *t)
{
    if (strlen(r) + strlen(t) + 1 < n) strcat(r, t);
    else if (strlen(r) + 5 < n && !strstr(r, " ...")) strcat(r, " ...");
}

/* Evaluate gathered records; returns 1 on FAIL, fills reasons. */
static int evaluate(const rec_t *all, int size, const char *exp, const char *explib, long total_err,
                    char *reasons, size_t rlen)
{
    int i, j, k, l, fail = 0, nexp = 0, matched = 0;
    char expc[1024], *tok, *save, tmp[S];
    reasons[0] = '\0';
    /* 1 + 2: per-host counts */
    snprintf(expc, sizeof expc, "%s", exp ? exp : "");
    for (tok = strtok_r(expc, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
        char *colon = strchr(tok, ':');
        int want, got = 0, pk[2] = { 0, 0 };
        if (!colon) continue;
        *colon = '\0'; want = atoi(colon + 1); nexp++;
        for (i = 0; i < size; i++) {
            if (strcmp(all[i].host, tok) != 0) continue;
            got++;
            if (all[i].ncores >= 1 && all[i].cores[0] / 10000 < 2) pk[all[i].cores[0] / 10000]++;
            if (all[i].local_size != want) {
                fail = 1;
                snprintf(tmp, sizeof tmp, " local_size(%s,rank%d)=%d", tok, i, all[i].local_size);
                add_reason(reasons, rlen, tmp);
            }
        }
        matched += got;
        printf("RANKMAP_HOST %s ranks=%d expected=%d socket0=%d socket1=%d\n", tok, got, want, pk[0], pk[1]);
        if (got != want) {
            fail = 1;
            snprintf(tmp, sizeof tmp, " count(%s)=%d!=%d", tok, got, want);
            add_reason(reasons, rlen, tmp);
        }
    }
    if (nexp == 0 || matched != size) {
        fail = 1;
        snprintf(tmp, sizeof tmp, " ranks_on_unexpected_hosts=%d", size - matched);
        add_reason(reasons, rlen, tmp);
    }
    for (i = 0; i < size; i++) {
        /* 3: bound to one physical core, two independent sources */
        if (all[i].ncpus < 1 || all[i].topo_missing) {
            fail = 1;
            snprintf(tmp, sizeof tmp, " rank%d_topology_unreadable(ncpus=%d,missing=%d)", i, all[i].ncpus,
                     all[i].topo_missing);
            add_reason(reasons, rlen, tmp);
        } else {
            if (all[i].ncores != 1) {
                fail = 1;
                snprintf(tmp, sizeof tmp, " rank%d_not_bound(%s:%d_cores,cpus=%.40s)", i, all[i].host,
                         all[i].ncores, all[i].cpus);
                add_reason(reasons, rlen, tmp);
            }
            if (!mask_subset(all[i].mask, all[i].sib_first)) {
                fail = 1;
                snprintf(tmp, sizeof tmp, " rank%d_mask_beyond_siblings(%s,cpus=%.40s)", i, all[i].host, all[i].cpus);
                add_reason(reasons, rlen, tmp);
            }
        }
        /* 5: library */
        if (explib && explib[0] && strcmp(all[i].lib, explib) != 0) {
            fail = 1;
            snprintf(tmp, sizeof tmp, " rank%d_lib=%.100s", i, all[i].lib[0] ? all[i].lib : "none");
            add_reason(reasons, rlen, tmp);
        }
        /* 4: no core sharing with any other rank of the same host */
        for (j = 0; j < i; j++) {
            int cpu_overlap, core_overlap = 0, sib_overlap;
            if (strcmp(all[i].host, all[j].host) != 0) continue;
            cpu_overlap = mask_meets(all[i].mask, all[j].mask);
            for (k = 0; k < all[i].ncores; k++)
                for (l = 0; l < all[j].ncores; l++)
                    if (all[i].cores[k] == all[j].cores[l]) core_overlap = 1;
            sib_overlap = mask_meets(all[i].sib, all[j].mask) || mask_meets(all[j].sib, all[i].mask);
            if (cpu_overlap || core_overlap || sib_overlap) {
                fail = 1;
                snprintf(tmp, sizeof tmp, " ranks%d+%d_share_core(%s,cpus=%.20s/%.20s,cpu=%d,core=%d,sib=%d)", j, i,
                         all[i].host, all[j].cpus, all[i].cpus, cpu_overlap, core_overlap, sib_overlap);
                add_reason(reasons, rlen, tmp);
            }
        }
    }
    /* 6 */
    if (total_err != 0) {
        fail = 1;
        snprintf(tmp, sizeof tmp, " data_errors=%ld", total_err);
        add_reason(reasons, rlen, tmp);
    }
    return fail;
}

#ifndef RANKMAP_UNIT_TEST
#include <mpi.h>
#include <sched.h>
#include <unistd.h>
#include <limits.h>
#include <dirent.h>

static int read_sys(int cpu, const char *what, char *out, int n)
{
    char p[128];
    FILE *f;
    snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/topology/%s", cpu, what);
    out[0] = '\0';
    if ((f = fopen(p, "r")) != NULL) {
        if (fgets(out, n, f) == NULL) out[0] = '\0';
        fclose(f);
    }
    out[strcspn(out, "\n")] = '\0';
    return out[0] != '\0';
}

static void mapped_libmpi(char *out, int n)
{
    char line[1024], *p;
    FILE *f = fopen("/proc/self/maps", "r");
    out[0] = '\0';
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        p = strchr(line, '/');
        if (p && strstr(p, "/libmpi.so")) {
            char rp[PATH_MAX];
            p[strcspn(p, "\n")] = '\0';
            snprintf(out, n, "%s", realpath(p, rp) ? rp : p);
            break;
        }
    }
    fclose(f);
}

static void thread_masks(rec_t *me)   /* every thread's Cpus_allowed_list (recorded only) */
{
    DIR *d = opendir("/proc/self/task");
    struct dirent *e;
    char p[128], line[512], tmp[S];
    if (!d) return;
    while ((e = readdir(d)) != NULL) {
        FILE *f;
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "/proc/self/task/%s/status", e->d_name);
        if ((f = fopen(p, "r")) == NULL) continue;
        while (fgets(line, sizeof line, f)) {
            if (strncmp(line, "Cpus_allowed_list:", 18) == 0) {
                char *v = line + 18;
                while (*v == ' ' || *v == '\t') v++;
                v[strcspn(v, "\n")] = '\0';
                me->nthreads++;
                if (strcmp(v, me->cpus) != 0) me->nthreads_other_mask++;
                snprintf(tmp, sizeof tmp, "%s%s:%s", me->threads[0] ? ";" : "", e->d_name, v);
                if (strlen(me->threads) + strlen(tmp) + 1 < sizeof me->threads) strcat(me->threads, tmp);
            }
        }
        fclose(f);
    }
    closedir(d);
}

static unsigned char pat(int src, size_t i, size_t len)
{
    return (unsigned char)((src * 131u + i * 7u + len) & 0xffu);
}

static long data_check(int rank, int size)
{
    static const int shifts[] = { 1, 19, 37, 64 };
    static const size_t lens[] = { 1, 8192, 16384, 16385, 65536, 1048576, 4194304 };
    long err = 0;
    size_t i, k, j;
    for (k = 0; k < sizeof shifts / sizeof shifts[0]; k++) {
        int s = shifts[k] % size, dst = (rank + s) % size, src = (rank - s + size) % size;
        for (j = 0; j < sizeof lens / sizeof lens[0]; j++) {
            size_t len = lens[j];
            unsigned char *sb = malloc(len), *rb = malloc(len);
            if (!sb || !rb) { free(sb); free(rb); return err + 1000000; }
            for (i = 0; i < len; i++) { sb[i] = pat(rank, i, len); rb[i] = 0; }
            MPI_Sendrecv(sb, (int)len, MPI_BYTE, dst, 100 + (int)j, rb, (int)len, MPI_BYTE, src,
                         100 + (int)j, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
            for (i = 0; i < len; i++) if (rb[i] != pat(src, i, len)) err++;
            free(sb); free(rb);
        }
    }
    {   /* 1 MB broadcast from rank 0 */
        size_t len = 1048576;
        unsigned char *b = malloc(len);
        if (!b) return err + 1000000;
        for (i = 0; i < len; i++) b[i] = rank == 0 ? pat(0, i, len) : 0;
        MPI_Bcast(b, (int)len, MPI_BYTE, 0, MPI_COMM_WORLD);
        for (i = 0; i < len; i++) if (b[i] != pat(0, i, len)) err++;
        free(b);
    }
    {   /* alltoall: element for d from r = r * 100000 + d */
        int *sb = malloc(sizeof(int) * size), *rb = malloc(sizeof(int) * size), d;
        if (!sb || !rb) { free(sb); free(rb); return err + 1000000; }
        for (d = 0; d < size; d++) { sb[d] = rank * 100000 + d; rb[d] = -1; }
        MPI_Alltoall(sb, 1, MPI_INT, rb, 1, MPI_INT, MPI_COMM_WORLD);
        for (d = 0; d < size; d++) if (rb[d] != d * 100000 + rank) err++;
        free(sb); free(rb);
    }
    {   /* allreduce of the ranks */
        long v = rank, sum = 0;
        MPI_Allreduce(&v, &sum, 1, MPI_LONG, MPI_SUM, MPI_COMM_WORLD);
        if (sum != (long)size * (size - 1) / 2) err++;
    }
    return err;
}

int main(int argc, char **argv)
{
    int rank, size, i, c, k, fail = 0;
    rec_t me, *all = NULL;
    MPI_Comm node;
    cpu_set_t set;
    char tmp[S], v1[64], v2[64], sibs[S];
    static char reasons[8192];
    long total_err = 0;

    MPI_Init(&argc, &argv);   /* MVAPICH2 applies its binding here */
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);
    memset(&me, 0, sizeof me);
    me.rank = rank;
    gethostname(me.host, sizeof me.host - 1);
    me.host[strcspn(me.host, ".")] = '\0';
    MPI_Comm_split_type(MPI_COMM_WORLD, MPI_COMM_TYPE_SHARED, rank, MPI_INFO_NULL, &node);
    MPI_Comm_rank(node, &me.local_rank);
    MPI_Comm_size(node, &me.local_size);
    me.first_cpu = -1;
    CPU_ZERO(&set);
    if (sched_getaffinity(0, sizeof set, &set) == 0) {
        for (c = 0; c < CPU_SETSIZE && c < MAXCPU; c++) {
            int pkg, core, key, seen = 0;
            if (!CPU_ISSET(c, &set)) continue;
            bit_set(me.mask, c);
            if (me.first_cpu < 0) me.first_cpu = c;
            me.ncpus++;
            snprintf(tmp, sizeof tmp, "%s%d", me.cpus[0] ? "," : "", c);
            if (strlen(me.cpus) + strlen(tmp) + 1 < sizeof me.cpus) strcat(me.cpus, tmp);
            if (!read_sys(c, "physical_package_id", v1, sizeof v1) || !read_sys(c, "core_id", v2, sizeof v2) ||
                !read_sys(c, "thread_siblings_list", sibs, sizeof sibs)) {
                me.topo_missing++;
                continue;
            }
            pkg = atoi(v1); core = atoi(v2); key = pkg * 10000 + core;
            parse_list(sibs, me.sib);
            if (c == me.first_cpu) parse_list(sibs, me.sib_first);
            for (k = 0; k < me.ncores; k++) if (me.cores[k] == key) seen = 1;
            if (!seen && me.ncores < MAXCORES) me.cores[me.ncores++] = key;
            snprintf(tmp, sizeof tmp, "%scpu%d:pkg%d/core%d/sib%s", me.topo[0] ? ";" : "", c, pkg, core, sibs);
            if (strlen(me.topo) + strlen(tmp) + 1 < sizeof me.topo) strcat(me.topo, tmp);
            else if (strlen(me.topo) + 4 < sizeof me.topo && !strstr(me.topo, "...")) strcat(me.topo, "...");
        }
    }
    me.cpu_now = sched_getcpu();   /* recorded only */
    thread_masks(&me);
    mapped_libmpi(me.lib, sizeof me.lib);
    me.errors = data_check(rank, size);
    MPI_Allreduce(&me.errors, &total_err, 1, MPI_LONG, MPI_SUM, MPI_COMM_WORLD);

    if (rank == 0) all = malloc(sizeof(rec_t) * size);
    MPI_Gather(&me, (int)sizeof me, MPI_BYTE, all, (int)sizeof me, MPI_BYTE, 0, MPI_COMM_WORLD);

    if (rank == 0) {
        char ver[MPI_MAX_LIBRARY_VERSION_STRING];
        int vl;
        MPI_Get_library_version(ver, &vl);
        ver[strcspn(ver, "\n")] = '\0';
        printf("RANKMAP_INFO size=%d library=\"%s\"\n", size, ver);
        for (i = 0; i < size; i++)
            printf("RANKMAP rank=%d host=%s local=%d/%d mask_ncpus=%d mask=%s cores_in_mask=%d topo=%s "
                   "cpu_now(recorded_only)=%d threads=%d threads_other_mask=%d thread_masks=%s errors=%ld lib=%s\n",
                   all[i].rank, all[i].host, all[i].local_rank, all[i].local_size, all[i].ncpus, all[i].cpus,
                   all[i].ncores, all[i].topo, all[i].cpu_now, all[i].nthreads, all[i].nthreads_other_mask,
                   all[i].threads, all[i].errors, all[i].lib);
        fail = evaluate(all, size, argc > 1 ? argv[1] : "", argc > 2 ? argv[2] : "", total_err,
                        reasons, sizeof reasons);
        printf("RANKMAP_DATA errors=%ld\n", total_err);
        printf("RANKMAP_RESULT %s%s\n", fail ? "FAIL" : "PASS", reasons);
        fflush(stdout);
        free(all);
    }
    MPI_Comm_free(&node);
    MPI_Finalize();
    return fail;
}
#endif
