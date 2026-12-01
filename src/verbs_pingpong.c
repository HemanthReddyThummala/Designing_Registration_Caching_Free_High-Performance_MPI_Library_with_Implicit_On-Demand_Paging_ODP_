/*
 * verbs_pingpong.c - IB verbs-level experiments of the paper, Section III.
 *
 *   -t lat   ping-pong latency, send/recv over RC          (paper Fig. 4a, 5, 6)
 *   -t bw    uni-directional bandwidth, send/recv over RC  (paper Fig. 4b)
 *   -t reg   memory registration cost, pinned vs ODP       (motivation, Sec. I-II)
 *   -t probe print ODP capabilities and try an implicit registration
 *   -t prefetch  time ONE prefetch call (ibv_exp_prefetch_mr) on explicit-ODP
 *            and implicit keys, pages already mapped vs. fresh pages (D-025 follow-up)
 *
 * Memory modes (-m):
 *   pin   classic pinned registration of the buffer (paper: "Pin-down")
 *   odp   explicit ODP registration of the buffer   (paper: "Explicit-ODP")
 *   iodp  ONE implicit ODP key for the whole address space (paper: "Implicit-ODP")
 *
 * Paper methodology reproduced: buffer allocated once at start, 1000 iterations
 * per size, NO warm-up iterations (-w 0), separate buffers per size for the
 * page-count experiment (-x), per-iteration latency at 1 MB (-I), RNR timer (-r).
 *
 * Start the server first (no -c), then the client with -c <server-host>.
 * Both sides must get the same options.
 */
#include "odp_common.h"
#include <errno.h>
#include <getopt.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>

enum { T_LAT, T_BW, T_REG, T_PROBE, T_PREFETCH };
enum { M_PIN, M_ODP, M_IODP };
static const char *mode_name[] = { "pin", "odp", "iodp" };

static struct {
    const char *server, *dev;
    int port, test, mode, iters, warmup, separate, rnr, window, reps;
    size_t min, max, iter_size;
} o = { NULL, "mlx5_0", 18515, T_LAT, M_PIN, 1000, 0, 0, 12, 64, 1, 1, 1 << 20, 0 };

static ibdev_t D;
static struct ibv_qp *QP;
static int FD, is_server;
static struct ibv_mr *IMR;          /* implicit MR (iodp)                  */
static char *CTRL;                  /* small pinned control buffer (bw ack) */
static struct ibv_mr *CTRL_MR;

#define WR_SEND 1
#define WR_RECV 2
#define WR_ACK  3

static void post_recv(void *buf, size_t len, uint32_t lkey, uint64_t id)
{
    struct ibv_sge s = { (uintptr_t)buf, (uint32_t)len, lkey };
    struct ibv_recv_wr wr, *bad;
    memset(&wr, 0, sizeof(wr));
    wr.wr_id = id; wr.sg_list = &s; wr.num_sge = 1;
    if (ibv_post_recv(QP, &wr, &bad)) DIE("ibv_post_recv: %s", strerror(errno));
}

static void post_send(void *buf, size_t len, uint32_t lkey, uint64_t id)
{
    struct ibv_sge s = { (uintptr_t)buf, (uint32_t)len, lkey };
    struct ibv_send_wr wr, *bad;
    memset(&wr, 0, sizeof(wr));
    wr.wr_id = id; wr.sg_list = &s; wr.num_sge = 1;
    wr.opcode = IBV_WR_SEND; wr.send_flags = IBV_SEND_SIGNALED;
    if (ibv_post_send(QP, &wr, &bad)) DIE("ibv_post_send: %s", strerror(errno));
}

/* busy-poll until `n` completions with wr_id == id have been seen */
static int pending_other[4];
static void wait_wc(uint64_t id, int n)
{
    struct ibv_wc wc[16];
    while (pending_other[id] < n) {
        int k = ibv_poll_cq(D.cq, 16, wc);
        if (k < 0) DIE("ibv_poll_cq failed");
        for (int i = 0; i < k; i++) {
            if (wc[i].status != IBV_WC_SUCCESS)
                DIE("completion error: %s (wr_id %llu)", ibv_wc_status_str(wc[i].status),
                    (unsigned long long)wc[i].wr_id);
            pending_other[wc[i].wr_id]++;
        }
    }
    pending_other[id] -= n;
}

/* ---------------- buffers ---------------- */
typedef struct { char *buf; struct ibv_mr *mr; uint32_t lkey; double reg_us; } membuf_t;

static void buf_get(membuf_t *b, size_t len)
{
    if (posix_memalign((void **)&b->buf, 4096, len)) DIE("posix_memalign(%zu)", len);
    memset(b->buf, 0xab, len);                     /* CPU touches pages (allocated by malloc) */
    b->mr = NULL;
    double t0 = now_us();
    if (o.mode == M_PIN)       b->mr = mr_reg(&D, b->buf, len, 0, 1);
    else if (o.mode == M_ODP)  b->mr = mr_reg(&D, b->buf, len, 1, 1);
    b->reg_us = now_us() - t0;
    if (o.mode == M_IODP) b->lkey = IMR->lkey;
    else {
        if (!b->mr) DIE("registration (%s, %zu bytes) failed: %s", mode_name[o.mode], len, strerror(errno));
        b->lkey = b->mr->lkey;
    }
}

static void buf_put(membuf_t *b)
{
    if (b->mr) ibv_dereg_mr(b->mr);
    free(b->buf);
}

/* ---------------- tests ---------------- */
static int cmp_d(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static void run_lat(void)
{
    membuf_t shared, b;
    /* separate mode: every size gets its own buffer, kept until the end so that
       malloc cannot hand back pages the HCA has already mapped (Fig. 5 method) */
    membuf_t keep[64];
    int nkeep = 0;
    if (!o.separate) buf_get(&shared, o.max);
    int total = o.warmup + o.iters;
    double *lat = malloc(sizeof(double) * total);

    printf("LAT_HEADER,mode,role,size,iters,warmup,separate,rnr_code,avg_us,median_us,min_us,max_us,"
           "first_us,second_us,reg_us,vmpin_kb,odp_counters\n");
    for (size_t s = o.min; s <= o.max; s *= 2) {
        if (o.separate) buf_get(&b, s); else b = shared;
        odp_ctr_t c0, c1;
        odp_ctr_read(D.name, &c0);
        if (is_server) post_recv(b.buf, s, b.lkey, WR_RECV);
        oob_barrier(FD);

        for (int i = 0; i < total; i++) {
            if (!is_server) {
                post_recv(b.buf, s, b.lkey, WR_RECV);
                double t0 = now_us();
                post_send(b.buf, s, b.lkey, WR_SEND);
                wait_wc(WR_SEND, 1);
                wait_wc(WR_RECV, 1);
                lat[i] = (now_us() - t0) / 2.0;
            } else {
                double t0 = now_us();
                wait_wc(WR_RECV, 1);
                if (i + 1 < total) post_recv(b.buf, s, b.lkey, WR_RECV);
                post_send(b.buf, s, b.lkey, WR_SEND);
                wait_wc(WR_SEND, 1);
                lat[i] = now_us() - t0;   /* server-side: not a latency, kept for reference */
            }
        }
        odp_ctr_read(D.name, &c1);
        char cd[512];
        odp_ctr_delta(&c0, &c1, cd, sizeof(cd));

        double sum = 0, mn = 1e30, mx = 0;
        for (int i = o.warmup; i < total; i++) {
            sum += lat[i]; if (lat[i] < mn) mn = lat[i]; if (lat[i] > mx) mx = lat[i];
        }
        double *srt = malloc(sizeof(double) * o.iters);
        memcpy(srt, lat + o.warmup, sizeof(double) * o.iters);
        qsort(srt, o.iters, sizeof(double), cmp_d);
        printf("LAT,%s,%s,%zu,%d,%d,%d,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.1f,%ld,%s\n",
               mode_name[o.mode], is_server ? "server" : "client", s, o.iters, o.warmup,
               o.separate, o.rnr, sum / o.iters, srt[o.iters / 2], mn, mx,
               lat[0], total > 1 ? lat[1] : 0.0, b.reg_us, proc_status_kb("VmPin"), cd);
        free(srt);
        if (!is_server && o.iter_size == s)
            for (int i = 0; i < total; i++)
                printf("ITER,%s,%zu,%d,%d,%.3f\n", mode_name[o.mode], s, o.rnr, i + 1, lat[i]);
        fflush(stdout);
        if (o.separate && nkeep < 64) keep[nkeep++] = b;
    }
    if (!o.separate) buf_put(&shared);
    for (int i = 0; i < nkeep; i++) buf_put(&keep[i]);
    free(lat);
}

static void run_bw(void)
{
    membuf_t b;
    buf_get(&b, o.max);
    int W = o.window;
    printf("BW_HEADER,mode,role,size,iters,window,rnr_code,MBps,first_window_us,vmpin_kb,odp_counters\n");
    for (size_t s = o.min; s <= o.max; s *= 2) {
        odp_ctr_t c0, c1;
        odp_ctr_read(D.name, &c0);
        if (!is_server) post_recv(CTRL, 64, CTRL_MR->lkey, WR_ACK);
        oob_barrier(FD);
        double t0 = now_us(), first = 0;
        for (int it = 0; it < o.warmup + o.iters; it++) {
            if (it == o.warmup) t0 = now_us();
            double tw = now_us();
            if (is_server) {
                for (int w = 0; w < W; w++) post_recv(b.buf, s, b.lkey, WR_RECV);
                post_send(CTRL, 4, CTRL_MR->lkey, WR_SEND);   /* "receives are posted" */
                wait_wc(WR_SEND, 1);
                wait_wc(WR_RECV, W);
            } else {
                wait_wc(WR_ACK, 1);
                if (it + 1 < o.warmup + o.iters) post_recv(CTRL, 64, CTRL_MR->lkey, WR_ACK);
                for (int w = 0; w < W; w++) post_send(b.buf, s, b.lkey, WR_SEND);
                wait_wc(WR_SEND, W);
            }
            if (it == 0) first = now_us() - tw;
        }
        double el = now_us() - t0;
        oob_barrier(FD);
        odp_ctr_read(D.name, &c1);
        char cd[512];
        odp_ctr_delta(&c0, &c1, cd, sizeof(cd));
        printf("BW,%s,%s,%zu,%d,%d,%d,%.2f,%.1f,%ld,%s\n", mode_name[o.mode],
               is_server ? "server" : "client", s, o.iters, W, o.rnr,
               (double)s * W * o.iters / el, first, proc_status_kb("VmPin"), cd);
        fflush(stdout);
    }
    buf_put(&b);
}

/* registration cost: single process, no peer needed */
static void run_reg(void)
{
    printf("REG_HEADER,kind,size,reps,reg_us_avg,dereg_us_avg,first_reg_us\n");
    for (size_t s = 4096; s <= o.max; s *= 4) {
        char *buf;
        if (posix_memalign((void **)&buf, 4096, s)) DIE("alloc");
        memset(buf, 1, s);
        for (int kind = 0; kind < 2; kind++) {
            if (kind == 1 && !odp_build_support()) continue;
            double r = 0, d = 0, first = 0;
            int ok = 0;
            for (int i = 0; i < o.reps; i++) {
                double t0 = now_us();
                struct ibv_mr *mr = mr_reg(&D, buf, s, kind, 1);
                double t1 = now_us();
                if (!mr) { printf("REG_FAIL,%s,%zu,%s\n", kind ? "odp" : "pin", s, strerror(errno)); break; }
                ibv_dereg_mr(mr);
                double t2 = now_us();
                if (i == 0) first = t1 - t0;
                r += t1 - t0; d += t2 - t1; ok++;
            }
            if (ok) printf("REG,%s,%zu,%d,%.2f,%.2f,%.2f\n", kind ? "odp" : "pin", s, ok, r / ok, d / ok, first);
        }
        free(buf);
        fflush(stdout);
    }
    double t0 = now_us();
    struct ibv_mr *imr = mr_reg_implicit(&D, 0);
    double t1 = now_us();
    if (imr) { ibv_dereg_mr(imr); printf("REG,implicit,whole_address_space,1,%.2f,%.2f,%.2f\n", t1 - t0, now_us() - t1, t1 - t0); }
    else printf("REG_FAIL,implicit,whole_address_space,%s\n", strerror(errno));
}

/* prefetch call cost: single process, no peer needed (D-025 follow-up).
 *   state "mapped": same buffer, its pages already mapped for the HCA by a first
 *                   prefetch; then PF_MAPPED_REPS timed calls (the situation of
 *                   Optimal/Explicit-ODP in the OSU loop of job 34027)
 *   state "fresh" : PF_FRESH_BUFS new mmap'ed buffers (CPU-touched, not yet
 *                   mapped for the HCA); one timed call each                  */
#define PF_MAPPED_REPS 200
#define PF_FRESH_BUFS  20
static void pf_stats(const char *kind, size_t s, const char *state, double *t, int n, int fails,
                     const odp_ctr_t *c0)
{
    odp_ctr_t c1;
    char cd[512];
    odp_ctr_read(D.name, &c1);
    odp_ctr_delta(c0, &c1, cd, sizeof(cd));
    double sum = 0, mn = 1e30, mx = 0;
    for (int i = 0; i < n; i++) { sum += t[i]; if (t[i] < mn) mn = t[i]; if (t[i] > mx) mx = t[i]; }
    qsort(t, n, sizeof(double), cmp_d);
    printf("PF,%s,%zu,%s,%d,%.2f,%.2f,%.2f,%.2f,%d,%s\n", kind, s, state, n,
           n ? sum / n : 0, n ? t[n / 2] : 0, n ? mn : 0, n ? mx : 0, fails, cd);
    fflush(stdout);
}

static void run_prefetch(void)
{
    if (!odp_build_support()) DIE("this binary was built without an ODP API");
    struct ibv_mr *imr = mr_reg_implicit(&D, 0);
    printf("INFO,implicit_registration=%s\n", imr ? "OK" : "FAILED");
    printf("PF_HEADER,kind,size,state,calls,avg_us,median_us,min_us,max_us,failed_calls,odp_counters\n");
    double t[PF_MAPPED_REPS];
    for (int kind = 0; kind < 2; kind++) {           /* 0 = explicit ODP MR, 1 = implicit MR */
        const char *kn = kind ? "implicit" : "explicit";
        if (kind == 1 && !imr) continue;
        for (size_t s = 4096; s <= (4u << 20); s *= 4) {
            /* -- mapped -- */
            char *buf = mmap(NULL, s, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (buf == MAP_FAILED) DIE("mmap %zu", s);
            memset(buf, 1, s);
            struct ibv_mr *mr = kind ? imr : mr_reg(&D, buf, s, 1, 0);
            if (!mr) DIE("explicit ODP registration of %zu bytes failed: %s", s, strerror(errno));
            mr_prefetch(&D, mr, buf, s);              /* first call maps the pages (not timed) */
            odp_ctr_t c0;
            odp_ctr_read(D.name, &c0);
            int fails = 0;
            for (int i = 0; i < PF_MAPPED_REPS; i++) {
                double t0 = now_us();
                if (mr_prefetch(&D, mr, buf, s)) fails++;
                t[i] = now_us() - t0;
            }
            pf_stats(kn, s, "mapped", t, PF_MAPPED_REPS, fails, &c0);
            if (!kind) ibv_dereg_mr(mr);
            munmap(buf, s);

            /* -- fresh -- */
            odp_ctr_read(D.name, &c0);
            fails = 0;
            for (int i = 0; i < PF_FRESH_BUFS; i++) {
                char *fb = mmap(NULL, s, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
                if (fb == MAP_FAILED) DIE("mmap %zu", s);
                memset(fb, 1, s);                     /* CPU-touched, not mapped for the HCA */
                struct ibv_mr *fmr = kind ? imr : mr_reg(&D, fb, s, 1, 0);
                if (!fmr) DIE("explicit ODP registration of %zu bytes failed: %s", s, strerror(errno));
                double t0 = now_us();
                if (mr_prefetch(&D, fmr, fb, s)) fails++;
                t[i] = now_us() - t0;
                if (!kind) ibv_dereg_mr(fmr);
                munmap(fb, s);
            }
            pf_stats(kn, s, "fresh", t, PF_FRESH_BUFS, fails, &c0);
        }
    }
    if (imr) ibv_dereg_mr(imr);
}

static void run_probe(void)
{
    printf("PROBE,device=%s,fw=%s,odp_build_support=%d,odp_caps_known=%d,general=0x%llx,rc=0x%x,"
           "implicit_bit=%d,odp_max_mr=%llu\n", D.name, D.fw, odp_build_support(), D.odp_known,
           (unsigned long long)D.odp_general, D.odp_rc, D.odp_implicit_bit,
           (unsigned long long)D.odp_max_mr);
    struct ibv_mr *imr = mr_reg_implicit(&D, 0);
    printf("PROBE_IMPLICIT_REG=%s errno=%d (%s)\n", imr ? "OK" : "FAILED", imr ? 0 : errno,
           imr ? "-" : strerror(errno));
    if (imr) ibv_dereg_mr(imr);
    char buf[4096] __attribute__((aligned(4096)));
    struct ibv_mr *emr = mr_reg(&D, buf, sizeof(buf), 1, 0);
    printf("PROBE_EXPLICIT_REG=%s\n", emr ? "OK" : "FAILED");
    if (emr) ibv_dereg_mr(emr);
}

static void usage(void)
{
    fprintf(stderr,
        "usage: verbs_pingpong [-c server] [-p port] [-d dev] [-t lat|bw|reg|probe|prefetch] [-m pin|odp|iodp]\n"
        "       [-n iters=1000] [-w warmup=0] [-a minsize=1] [-b maxsize=1M] [-x (separate buffers)]\n"
        "       [-I size (print every iteration)] [-r rnr_code=12] [-W window=64] [-R reps=1]\n");
    exit(2);
}

int main(int argc, char **argv)
{
    int c;
    while ((c = getopt(argc, argv, "c:p:d:t:m:n:w:a:b:xI:r:W:R:h")) != -1) {
        switch (c) {
        case 'c': o.server = optarg; break;
        case 'p': o.port = atoi(optarg); break;
        case 'd': o.dev = optarg; break;
        case 't': o.test = !strcmp(optarg, "lat") ? T_LAT : !strcmp(optarg, "bw") ? T_BW :
                           !strcmp(optarg, "reg") ? T_REG : !strcmp(optarg, "probe") ? T_PROBE :
                           !strcmp(optarg, "prefetch") ? T_PREFETCH : -1;
                  if (o.test < 0) usage(); break;
        case 'm': o.mode = !strcmp(optarg, "pin") ? M_PIN : !strcmp(optarg, "odp") ? M_ODP :
                           !strcmp(optarg, "iodp") ? M_IODP : -1;
                  if (o.mode < 0) usage(); break;
        case 'n': o.iters = atoi(optarg); break;
        case 'w': o.warmup = atoi(optarg); break;
        case 'a': o.min = strtoull(optarg, NULL, 0); break;
        case 'b': o.max = strtoull(optarg, NULL, 0); break;
        case 'x': o.separate = 1; break;
        case 'I': o.iter_size = strtoull(optarg, NULL, 0); break;
        case 'r': o.rnr = atoi(optarg); break;
        case 'W': o.window = atoi(optarg); break;
        case 'R': o.reps = atoi(optarg); break;
        default: usage();
        }
    }
    if (o.iters < 1 || o.min < 1 || o.max < o.min) usage();
    is_server = (o.server == NULL);
    setvbuf(stdout, NULL, _IOLBF, 0);

    ib_open(&D, o.dev, 1024);
    char host[128] = "";
    gethostname(host, sizeof(host));
    printf("INFO,host=%s,device=%s,fw=%s,lid=%u,active_mtu_code=%d,test=%d,mode=%s,role=%s,"
           "rnr_code=%d(%s ms),iters=%d,warmup=%d\n", host, D.name, D.fw, D.lid, D.mtu, o.test,
           mode_name[o.mode], o.test >= T_REG ? "single" : is_server ? "server" : "client",
           o.rnr, rnr_code_to_ms(o.rnr), o.iters, o.warmup);

    if (o.test == T_PROBE)    { run_probe(); return 0; }
    if (o.test == T_PREFETCH) { run_prefetch(); return 0; }
    if (o.test == T_REG)   { if (o.reps < 2) o.reps = 5; if (o.max < (256u << 20)) o.max = 256u << 20; run_reg(); return 0; }

    if (o.mode != M_PIN && !odp_build_support()) DIE("this binary was built without an ODP API");
    if (o.mode == M_IODP) {
        IMR = mr_reg_implicit(&D, 1);
        if (!IMR) IMR = mr_reg_implicit(&D, 0);
        if (!IMR) DIE("implicit ODP registration failed: %s  -> implicit ODP NOT available", strerror(errno));
        printf("INFO,implicit_mr_lkey=0x%x\n", IMR->lkey);
    }
    if (posix_memalign((void **)&CTRL, 4096, 4096)) DIE("alloc");
    CTRL_MR = mr_reg(&D, CTRL, 4096, 0, 0);
    if (!CTRL_MR) DIE("ctrl reg failed");

    QP = ib_create_rc_qp(&D, 2 * o.window + 8, 2 * o.window + 8);
    FD = oob_connect(o.server, o.port);
    uint32_t psn = (uint32_t)(lrand48() & 0xffffff);
    qp_info_t me, peer;
    ib_qp_info(&D, QP, psn, &me);
    oob_xchg(FD, &me, &peer, sizeof(me));
    ib_qp_connect(&D, QP, &peer, psn, o.rnr);
    oob_barrier(FD);

    if (o.test == T_LAT) run_lat(); else run_bw();

    oob_barrier(FD);
    printf("DONE\n");
    return 0;
}
