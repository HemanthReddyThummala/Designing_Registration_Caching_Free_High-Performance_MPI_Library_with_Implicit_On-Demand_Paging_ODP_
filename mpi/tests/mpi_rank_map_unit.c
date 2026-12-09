/* mpi_rank_map_unit.c - unit test of evaluate() in mpi_rank_map.c (D-048).
 * Build and run without MPI:  gcc -std=gnu99 -Wall -Wextra -o unit mpi_rank_map_unit.c && ./unit
 * Expected last line: UNIT_TESTS ALL_AS_EXPECTED (0 unexpected). */
#define RANKMAP_UNIT_TEST
#include "mpi_rank_map.c"

static const char *EXP = "compute00:19,compute01:19,compute02:18,compute03:18,compute04:18,compute05:18,compute06:18";
static const char *LIB = "/home/student4/BT2024105/mpi_work/install/lib/libmpi.so.12.1.1";
static const char *HOSTS[7] = { "compute00", "compute01", "compute02", "compute03", "compute04", "compute05", "compute06" };
static const int CNT[7] = { 19, 19, 18, 18, 18, 18, 18 };
static rec_t R[128];

static int smt(const char *h) { return !strcmp(h, "compute00") || !strcmp(h, "compute05"); }

/* add CPU c with given core id to rank r; siblings c,c+20 on SMT hosts */
static void add_cpu(rec_t *r, int c, int pkg, int core)
{
    int k, key = pkg * 10000 + core, seen = 0, base = c % 20;
    uint64_t s[MW] = { 0 };
    bit_set(r->mask, c);
    r->ncpus++;
    bit_set(s, base);
    if (smt(r->host)) bit_set(s, base + 20);
    for (k = 0; k < MW; k++) r->sib[k] |= s[k];
    if (r->first_cpu < 0) { r->first_cpu = c; memcpy(r->sib_first, s, sizeof s); }
    for (k = 0; k < r->ncores; k++) if (r->cores[k] == key) seen = 1;
    if (!seen) r->cores[r->ncores++] = key;
    snprintf(r->cpus + strlen(r->cpus), sizeof r->cpus - strlen(r->cpus), "%s%d", r->ncpus > 1 ? "," : "", c);
}
static int pkg_of(int c) { return (c % 20) < 10 ? 0 : 1; }
static int core_of(int c) { return (c % 20) % 10; }

static void build(void)
{
    int h, i, r = 0;
    memset(R, 0, sizeof R);
    for (h = 0; h < 7; h++)
        for (i = 0; i < CNT[h]; i++, r++) {
            R[r].rank = r; R[r].local_rank = i; R[r].local_size = CNT[h]; R[r].first_cpu = -1;
            snprintf(R[r].host, sizeof R[r].host, "%s", HOSTS[h]);
            snprintf(R[r].lib, sizeof R[r].lib, "%s", LIB);
            add_cpu(&R[r], i, pkg_of(i), core_of(i));      /* default: linear, CPU = local rank */
        }
}
static void reset_cpu(rec_t *r)
{
    memset(r->mask, 0, sizeof r->mask); memset(r->sib, 0, sizeof r->sib); memset(r->sib_first, 0, sizeof r->sib_first);
    r->ncpus = 0; r->ncores = 0; r->first_cpu = -1; r->cpus[0] = '\0';
}

static int nfail = 0;
static void expect(const char *name, int want_fail, long err, const char *must)
{
    char reasons[8192];
    int f;
    printf("--- %s\n", name);
    f = evaluate(R, 128, EXP, LIB, err, reasons, sizeof reasons);
    printf("    result=%s reasons=[%.200s]\n", f ? "FAIL" : "PASS", reasons);
    if (f != want_fail || (must && !strstr(reasons, must))) { printf("    *** UNEXPECTED\n"); nfail++; }
    else printf("    as expected\n");
}

int main(void)
{
    int i;
    {   /* T0: sibling-list parser */
        uint64_t m[MW] = { 0 }, n[MW] = { 0 }, want_m[MW] = { 0 }, want_n[MW] = { 0 };
        parse_list("0,20", m); bit_set(want_m, 0); bit_set(want_m, 20);
        parse_list("0-3,8", n); for (i = 0; i < 4; i++) bit_set(want_n, i); bit_set(want_n, 8);
        if (memcmp(m, want_m, sizeof m) || memcmp(n, want_n, sizeof n)) { puts("--- T0 parse_list *** UNEXPECTED"); nfail++; }
        else puts("--- T0 parse_list of 0,20 and 0-3,8 as expected");
    }
    build(); expect("T1 valid: linear one CPU per rank", 0, 0, NULL);

    build();   /* compute00 ranks 0..18: bound to both hyper-threads of their core */
    for (i = 0; i < 19; i++) add_cpu(&R[i], i + 20, pkg_of(i), core_of(i));
    expect("T2 valid: rank allowed on both siblings of ONE core (compute00)", 0, 0, NULL);

    build();   /* compute05 = ranks 92..109; rank 93 moved to CPU 20 = sibling of rank 92's CPU 0 */
    reset_cpu(&R[93]); add_cpu(&R[93], 20, 0, 0);
    expect("T3 core sharing via SMT sibling on compute05", 1, 0, "ranks92+93_share_core");

    build();   /* same, but core_id reported differently: only the sibling list reveals it */
    reset_cpu(&R[93]); add_cpu(&R[93], 20, 0, 99);
    expect("T4 sibling sharing caught by sibling list despite different core_id", 1, 0, "sib=1");

    build();   /* compute01 rank 20 unbound: all 20 CPUs */
    reset_cpu(&R[20]); for (i = 0; i < 20; i++) add_cpu(&R[20], i, pkg_of(i), core_of(i));
    expect("T5 unbound rank (affinity mask = whole node)", 1, 0, "rank20_not_bound");

    build();   /* compute02 rank 38: two different cores */
    reset_cpu(&R[38]); add_cpu(&R[38], 0, 0, 0); add_cpu(&R[38], 1, 0, 1);
    expect("T6 mask spans two physical cores", 1, 0, "rank38_not_bound");

    build();   /* compute03 ranks 56 and 57 on the same logical CPU */
    reset_cpu(&R[57]); add_cpu(&R[57], 0, 0, 0);
    expect("T7 two ranks on the same logical CPU", 1, 0, "ranks56+57_share_core");

    build(); snprintf(R[127].host, sizeof R[127].host, "compute07");
    expect("T8 rank on compute07 / wrong counts", 1, 0, "count(compute06)=17!=18");

    build(); snprintf(R[5].lib, sizeof R[5].lib, "/opt/apps/intel/mpi/intel64/lib/libmpi.so.12");
    expect("T9 rank maps another libmpi", 1, 0, "rank5_lib=");

    build(); R[7].topo_missing = 1;
    expect("T10 topology unreadable", 1, 0, "rank7_topology_unreadable");

    build(); expect("T11 data errors", 1, 3, "data_errors=3");

    build(); R[40].local_size = 17;
    expect("T12 local_size inconsistent", 1, 0, "local_size(compute02,rank40)=17");

    printf("UNIT_TESTS %s (%d unexpected)\n", nfail ? "FAILED" : "ALL_AS_EXPECTED", nfail);
    return nfail != 0;
}
