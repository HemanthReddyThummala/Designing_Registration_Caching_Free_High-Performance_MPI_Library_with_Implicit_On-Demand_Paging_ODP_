/*
 * prefetch_diag.c - read-only diagnostic for D-039 (job 31, "2a"):
 * where does the time of ibv_exp_prefetch_mr() go on our compute nodes?
 *
 *   H1: the MLNX_OFED 4.3 driver maps the pages INSIDE the system call
 *       (synchronous implementation).
 *   H2: the driver queues the work (schedule_work) and returns, but the kernel
 *       worker runs on the caller's own CPU and pre-empts the caller, so the
 *       caller waits for it anyway.
 *
 * Single process, no network traffic. The calling thread is bound to ONE CPU
 * of its own choice (-C cpu; our own process only, nothing system-wide).
 * For every timed call it records:
 *   wall_us   CLOCK_MONOTONIC around the call
 *   cpu_us    CLOCK_THREAD_CPUTIME_ID of the calling thread (user + kernel time
 *             spent BY THIS THREAD, including inside the system call)
 *   wait_us   increase of the thread's scheduler "run-queue wait" time
 *             (/proc/self/task/<tid>/schedstat, field 2): time this thread was
 *             runnable but another task ran on its CPU
 *   nivcsw / nvcsw  increase of involuntary / voluntary context switches of
 *             this thread (getrusage RUSAGE_THREAD)
 *   cpu_before / cpu_after  sched_getcpu() before and after the call
 *   pf_pages_ret / _1ms / _10ms  increase of the driver counter
 *             num_prefetch_pages (device-wide) read right after return, after a
 *             further 1 ms busy wait (no sleep) and after a further 10 ms sleep
 *
 * Expected signatures (decided BEFORE the run, see
 * reports/ASYNC_PREFETCH_INVESTIGATION.md Sec. 9):
 *   H1: cpu_us ~ wall_us, wait_us ~ 0, nivcsw ~ 0, pages counted at return.
 *   H2: cpu_us << wall_us, wait_us ~ wall_us - cpu_us, nivcsw >= 1 per call.
 *   Asynchronous on ANOTHER CPU (neither H1 nor H2): wall_us small and pages
 *   appearing only after return (pf_pages_1ms / _10ms > pf_pages_ret).
 *
 * Also aggregates per state/size the per-CPU kernel time from /proc/stat
 * (jiffies, coarse) for the caller's CPU and for all other CPUs.
 *
 *     prefetch_diag [-d mlx5_0] [-C cpu=2] [-n fresh_calls=50]
 */
#include "odp_common.h"
#include <errno.h>
#include <sched.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/syscall.h>

static ibdev_t D;
static pid_t TID;

static double ts_us(clockid_t c)
{
    struct timespec t;
    clock_gettime(c, &t);
    return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
}

static int schedstat(long long *run_ns, long long *wait_ns)
{
    char p[128];
    snprintf(p, sizeof(p), "/proc/self/task/%d/schedstat", (int)TID);
    FILE *f = fopen(p, "r");
    if (!f) return -1;
    long long slices;
    int n = fscanf(f, "%lld %lld %lld", run_ns, wait_ns, &slices);
    fclose(f);
    return n == 3 ? 0 : -1;
}

static long long pf_pages(void)
{
    odp_ctr_t c;
    odp_ctr_read(D.name, &c);
    for (int i = 0; i < c.n; i++)
        if (!strcmp(c.name[i], "num_prefetch_pages")) return c.val[i];
    return -1;
}

/* kernel ("system") jiffies of one CPU, or of all CPUs except 'skip' if cpu < 0 */
static long long sys_jiffies(int cpu, int skip)
{
    FILE *f = fopen("/proc/stat", "r");
    if (!f) return -1;
    char line[512];
    long long sum = 0;
    while (fgets(line, sizeof(line), f)) {
        int c;
        long long u, n, s, idle, io, irq, sirq;
        if (sscanf(line, "cpu%d %lld %lld %lld %lld %lld %lld %lld", &c, &u, &n, &s, &idle, &io, &irq, &sirq) != 8)
            continue;
        if ((cpu >= 0 && c == cpu) || (cpu < 0 && c != skip)) sum += s + irq + sirq;
    }
    fclose(f);
    return sum;
}

static void spin_us(double us)
{
    double t0 = ts_us(CLOCK_MONOTONIC);
    while (ts_us(CLOCK_MONOTONIC) - t0 < us) ;
}

static void one_call(const char *kind, const char *state, size_t s, int i, struct ibv_mr *mr, void *buf, int cpu)
{
    struct rusage r0, r1;
    long long run0 = 0, wait0 = 0, run1 = 0, wait1 = 0;
    long long p0 = pf_pages();
    int ss = schedstat(&run0, &wait0);
    getrusage(RUSAGE_THREAD, &r0);
    int c0 = sched_getcpu();
    double cpu0 = ts_us(CLOCK_THREAD_CPUTIME_ID);
    double w0 = ts_us(CLOCK_MONOTONIC);
    int rc = mr_prefetch(&D, mr, buf, s);
    double w1 = ts_us(CLOCK_MONOTONIC);
    double cpu1 = ts_us(CLOCK_THREAD_CPUTIME_ID);
    int c1 = sched_getcpu();
    getrusage(RUSAGE_THREAD, &r1);
    if (ss == 0) ss = schedstat(&run1, &wait1);
    long long pr = pf_pages();
    spin_us(1000);
    long long p1 = pf_pages();
    usleep(10000);
    long long p10 = pf_pages();
    printf("CALL,%s,%s,%zu,%d,%d,%.2f,%.2f,%.2f,%ld,%ld,%d,%d,%lld,%lld,%lld,%d\n",
           kind, state, s, i, rc, w1 - w0, cpu1 - cpu0,
           ss == 0 ? (wait1 - wait0) / 1e3 : -1.0,
           r1.ru_nivcsw - r0.ru_nivcsw, r1.ru_nvcsw - r0.ru_nvcsw, c0, c1,
           p0 >= 0 ? pr - p0 : -1, p0 >= 0 ? p1 - p0 : -1, p0 >= 0 ? p10 - p0 : -1, cpu);
}

int main(int argc, char **argv)
{
    const char *dev = "mlx5_0";
    int cpu = 2, nfresh = 50, opt;
    while ((opt = getopt(argc, argv, "d:C:n:")) != -1) {
        if (opt == 'd') dev = optarg;
        else if (opt == 'C') cpu = atoi(optarg);
        else if (opt == 'n') nfresh = atoi(optarg);
        else { fprintf(stderr, "usage: prefetch_diag [-d dev] [-C cpu] [-n fresh_calls]\n"); return 2; }
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    TID = (pid_t)syscall(SYS_gettid);
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    if (sched_setaffinity(0, sizeof(set), &set)) DIE("sched_setaffinity(cpu %d): %s", cpu, strerror(errno));
    if (!odp_build_support()) DIE("this binary was built without an ODP API");
    ib_open(&D, dev, 16);
    char host[128] = "";
    gethostname(host, sizeof(host));
    long long r, w;
    printf("INFO,host=%s,device=%s,fw=%s,bound_cpu=%d,schedstat=%s,num_prefetch_pages=%lld\n", host, D.name, D.fw,
           cpu, schedstat(&r, &w) == 0 ? "yes" : "no", pf_pages());
    struct ibv_mr *imr = mr_reg_implicit(&D, 0);
    printf("INFO,implicit_registration=%s\n", imr ? "OK" : "FAILED");
    printf("CALL_HEADER,kind,state,size,i,rc,wall_us,cpu_us,wait_us,nivcsw,nvcsw,cpu_before,cpu_after,"
           "pf_pages_ret,pf_pages_1ms,pf_pages_10ms,bound_cpu\n");
    for (int kind = 0; kind < 2; kind++) {
        const char *kn = kind ? "implicit" : "explicit";
        if (kind && !imr) continue;
        for (size_t s = 4096; s <= (4u << 20); s *= 16) {
            /* fresh: new CPU-touched buffer, pages not yet mapped for the HCA */
            long long j0 = sys_jiffies(cpu, -1), o0 = sys_jiffies(-1, cpu);
            for (int i = 0; i < nfresh; i++) {
                char *b = mmap(NULL, s, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
                if (b == MAP_FAILED) DIE("mmap %zu", s);
                memset(b, 1, s);
                struct ibv_mr *mr = kind ? imr : mr_reg(&D, b, s, 1, 0);
                if (!mr) DIE("explicit ODP registration of %zu bytes failed: %s", s, strerror(errno));
                one_call(kn, "fresh", s, i, mr, b, cpu);
                if (!kind) ibv_dereg_mr(mr);
                munmap(b, s);
            }
            printf("JIFFIES,%s,fresh,%zu,calls=%d,sys_jiffies_bound_cpu=%lld,sys_jiffies_other_cpus=%lld\n",
                   kn, s, nfresh, sys_jiffies(cpu, -1) - j0, sys_jiffies(-1, cpu) - o0);
            /* mapped: same buffer again, pages already mapped by a first call */
            char *b = mmap(NULL, s, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (b == MAP_FAILED) DIE("mmap %zu", s);
            memset(b, 1, s);
            struct ibv_mr *mr = kind ? imr : mr_reg(&D, b, s, 1, 0);
            if (!mr) DIE("explicit ODP registration failed: %s", strerror(errno));
            mr_prefetch(&D, mr, b, s);
            usleep(10000);
            for (int i = 0; i < 10; i++) one_call(kn, "mapped", s, i, mr, b, cpu);
            if (!kind) ibv_dereg_mr(mr);
            munmap(b, s);
        }
    }
    if (imr) ibv_dereg_mr(imr);
    printf("DONE\n");
    return 0;
}
