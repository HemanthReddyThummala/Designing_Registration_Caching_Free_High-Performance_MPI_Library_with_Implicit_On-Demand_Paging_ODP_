/*
 * mpi_rank_map.c - start-up, placement, binding, library and data check for
 * multi-node runs (A2, job script cluster_scripts/34_npb128_startup.pbs).
 * Test program only; it does not change the MPI library.
 *
 * Usage: mpiexec ... mpi_rank_map <expected placement> <expected libmpi path>
 *   expected placement: "compute00:19,compute01:19,compute02:18,..."
 *   expected libmpi:    real path of the validated libmpi.so.12.1.1
 *
 * Every rank records: host, local rank/size (MPI_Comm_split_type SHARED),
 * allowed CPU list (sched_getaffinity), current CPU, core_id / package of its
 * first allowed CPU and that CPU's SMT siblings (sysfs), and the real path of
 * the libmpi mapped into the process (/proc/self/maps). Rank 0 gathers all
 * records, prints one RANKMAP line per rank and checks:
 *   1. per-host rank counts equal the expected placement (no other host);
 *   2. local_size equals that count on every rank;
 *   3. every rank is bound to exactly one logical CPU;
 *   4. no two ranks of a host share a logical CPU or a physical core
 *      (package, core_id) - i.e. no SMT-sibling sharing;
 *   5. every rank maps the expected libmpi;
 *   6. data check: MPI_Sendrecv with shifts 1, 19, 37, 64 at 1 B .. 4 MB
 *      (eager, the 16 KB boundary, rendezvous) into freshly allocated
 *      buffers, a 1 MB MPI_Bcast, an MPI_Alltoall and an MPI_Allreduce,
 *      every byte verified; total errors must be 0.
 * Last line: "RANKMAP_RESULT PASS" or "RANKMAP_RESULT FAIL <reasons>";
 * the exit code of rank 0 is 0 on PASS and 1 on FAIL.
 */
#define _GNU_SOURCE
#include <mpi.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <limits.h>

#define S 256
typedef struct {
    int rank, local_rank, local_size, ncpus, cpu_now, first_cpu, core_id, pkg_id;
    long errors;
    char host[64], cpus[S], siblings[64], lib[S];
} rec_t;

static void read_sys(int cpu, const char *what, char *out, int n)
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
    int rank, size, i, j, c, fail = 0;
    rec_t me, *all = NULL;
    MPI_Comm node;
    cpu_set_t set;
    char reasons[4096] = "", tmp[S];
    long total_err = 0;

    MPI_Init(&argc, &argv);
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
    if (sched_getaffinity(0, sizeof set, &set) == 0) {
        for (c = 0; c < CPU_SETSIZE; c++) {
            if (!CPU_ISSET(c, &set)) continue;
            if (me.first_cpu < 0) me.first_cpu = c;
            me.ncpus++;
            if (strlen(me.cpus) < S - 8) {
                snprintf(tmp, sizeof tmp, "%s%d", me.cpus[0] ? "," : "", c);
                strcat(me.cpus, tmp);
            }
        }
    }
    me.cpu_now = sched_getcpu();
    me.core_id = me.pkg_id = -1;
    if (me.first_cpu >= 0) {
        read_sys(me.first_cpu, "core_id", tmp, sizeof tmp); me.core_id = tmp[0] ? atoi(tmp) : -1;
        read_sys(me.first_cpu, "physical_package_id", tmp, sizeof tmp); me.pkg_id = tmp[0] ? atoi(tmp) : -1;
        read_sys(me.first_cpu, "thread_siblings_list", me.siblings, sizeof me.siblings);
    }
    mapped_libmpi(me.lib, sizeof me.lib);
    me.errors = data_check(rank, size);
    MPI_Allreduce(&me.errors, &total_err, 1, MPI_LONG, MPI_SUM, MPI_COMM_WORLD);

    if (rank == 0) all = malloc(sizeof(rec_t) * size);
    MPI_Gather(&me, (int)sizeof me, MPI_BYTE, all, (int)sizeof me, MPI_BYTE, 0, MPI_COMM_WORLD);

    if (rank == 0) {
        char ver[MPI_MAX_LIBRARY_VERSION_STRING];
        int vl;
        const char *exp = argc > 1 ? argv[1] : "", *explib = argc > 2 ? argv[2] : "";
        char expc[1024], *tok, *save;
        MPI_Get_library_version(ver, &vl);
        ver[strcspn(ver, "\n")] = '\0';
        printf("RANKMAP_INFO size=%d library=\"%s\"\n", size, ver);
        for (i = 0; i < size; i++)
            printf("RANKMAP rank=%d host=%s local=%d/%d ncpus=%d cpus=%s cpu_now=%d pkg=%d core=%d siblings=%s errors=%ld lib=%s\n",
                   all[i].rank, all[i].host, all[i].local_rank, all[i].local_size, all[i].ncpus, all[i].cpus,
                   all[i].cpu_now, all[i].pkg_id, all[i].core_id, all[i].siblings, all[i].errors, all[i].lib);
        /* 1 + 2: per-host counts */
        snprintf(expc, sizeof expc, "%s", exp);
        {
            int nexp = 0, matched = 0;
            for (tok = strtok_r(expc, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
                char *colon = strchr(tok, ':');
                int want, got = 0, pk[4] = { 0, 0, 0, 0 };
                if (!colon) continue;
                *colon = '\0'; want = atoi(colon + 1); nexp++;
                for (i = 0; i < size; i++) {
                    if (strcmp(all[i].host, tok) != 0) continue;
                    got++;
                    if (all[i].pkg_id >= 0 && all[i].pkg_id < 4) pk[all[i].pkg_id]++;
                    if (all[i].local_size != want) {
                        fail = 1;
                        snprintf(tmp, sizeof tmp, " local_size(%s)=%d", tok, all[i].local_size);
                        if (strlen(reasons) < sizeof reasons - S) strcat(reasons, tmp);
                    }
                }
                matched += got;
                printf("RANKMAP_HOST %s ranks=%d expected=%d package0=%d package1=%d\n", tok, got, want, pk[0], pk[1]);
                if (got != want) {
                    fail = 1;
                    snprintf(tmp, sizeof tmp, " count(%s)=%d!=%d", tok, got, want);
                    if (strlen(reasons) < sizeof reasons - S) strcat(reasons, tmp);
                }
            }
            if (nexp == 0 || matched != size) {
                fail = 1;
                snprintf(tmp, sizeof tmp, " ranks_on_unexpected_hosts=%d", size - matched);
                strcat(reasons, tmp);
            }
        }
        /* 3 - 5 */
        for (i = 0; i < size; i++) {
            if (all[i].ncpus != 1) {
                fail = 1;
                snprintf(tmp, sizeof tmp, " rank%d_ncpus=%d", i, all[i].ncpus);
                if (strlen(reasons) < sizeof reasons - S) strcat(reasons, tmp);
            }
            if (explib[0] && strcmp(all[i].lib, explib) != 0) {
                fail = 1;
                snprintf(tmp, sizeof tmp, " rank%d_lib=%.100s", i, all[i].lib[0] ? all[i].lib : "none");
                if (strlen(reasons) < sizeof reasons - S) strcat(reasons, tmp);
            }
            for (j = 0; j < i; j++) {
                if (strcmp(all[i].host, all[j].host) != 0) continue;
                if (all[i].first_cpu == all[j].first_cpu ||
                    (all[i].core_id >= 0 && all[i].core_id == all[j].core_id && all[i].pkg_id == all[j].pkg_id)) {
                    fail = 1;
                    snprintf(tmp, sizeof tmp, " ranks%d+%d_share_core(%s cpu%d/cpu%d)", j, i, all[i].host,
                             all[j].first_cpu, all[i].first_cpu);
                    if (strlen(reasons) < sizeof reasons - S) strcat(reasons, tmp);
                }
            }
        }
        /* 6 */
        if (total_err != 0) {
            fail = 1;
            snprintf(tmp, sizeof tmp, " data_errors=%ld", total_err);
            strcat(reasons, tmp);
        }
        printf("RANKMAP_DATA errors=%ld\n", total_err);
        printf("RANKMAP_RESULT %s%s\n", fail ? "FAIL" : "PASS", reasons);
        fflush(stdout);
        free(all);
    }
    MPI_Comm_free(&node);
    MPI_Finalize();
    return fail;
}
