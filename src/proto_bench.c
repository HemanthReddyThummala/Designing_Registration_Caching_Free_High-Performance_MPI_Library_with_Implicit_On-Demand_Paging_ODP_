/*
 * proto_bench.c - the paper's MPI-level point-to-point designs (Section IV),
 * implemented as a small two-process messaging layer over IB verbs, plus
 * OSU-style latency and bandwidth tests (paper Fig. 11) and pinned-memory
 * accounting (paper Fig. 13).
 *
 * Schemes (-s), following paper Table II:
 *   pin      Pin-down: eager = copy into PINNED pre-registered bounce buffers;
 *            rendezvous = RTS/CTS + zero-copy RDMA WRITE + FIN, user buffers
 *            registered (pinned) through a REGISTRATION CACHE.
 *   xodp     Explicit-ODP: same protocols as pin, but user buffers are
 *            registered with explicit ODP (+prefetch) through the registration
 *            cache; bounce buffers stay pinned (paper Sec. V-D).
 *   basic    Implicit-ODP-Basic: ONE address-space key, NO registration cache.
 *            eager = copy into pre-allocated (not pinned) buffers (Fig. 8);
 *            rendezvous = packetized: chunks with header sent with IB SEND into
 *            pre-posted buffers and re-assembled at the receiver (Fig. 9).
 *   optimal  Implicit-ODP-Optimal: ONE address-space key, NO registration cache.
 *            eager as basic; rendezvous = RTS -> receiver posts USER buffer on
 *            a SECOND QP + prefetch -> CTS -> sender prefetch + IB SEND from
 *            the user buffer on the second QP (zero copy, Fig. 10b, Sec. IV-E).
 *
 * Address-space key (-k) for basic/optimal:
 *   implicit  true implicit ODP MR (whole address space) - as in the paper
 *   arena     SUBSTITUTE when implicit ODP is unavailable: one explicit-ODP MR
 *             over a large reserved virtual region registered once at init;
 *             all communication buffers are allocated from it. Still no
 *             registration cache and no pinning, but only arena memory is covered.
 *   auto      try implicit, fall back to arena (default)
 *
 * Usage: start server (no -c) first, then client with -c <server-host>.
 */
#include "odp_common.h"
#include <errno.h>
#include <getopt.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>

enum { S_PIN, S_XODP, S_BASIC, S_OPT };
static const char *sname[] = { "pin", "xodp", "basic", "optimal" };
enum { K_AUTO, K_IMPLICIT, K_ARENA, K_NONE };
static const char *kname[] = { "auto", "implicit", "arena", "none" };

enum { M_EAGER = 1, M_RTS, M_CTS, M_FIN, M_DATA0, M_DATA, M_CREDIT };

typedef struct __attribute__((packed)) {
    uint8_t  type;
    uint8_t  pad[3];
    uint32_t credits;   /* piggy-backed credit return */
    uint64_t len;       /* total message length       */
    uint64_t sreq;      /* sender request id          */
    uint64_t rreq;      /* receiver request id        */
    uint64_t raddr;     /* RDMA target address (pin/xodp CTS) */
    uint32_t rkey;
    uint32_t clen;      /* bytes of payload in this packet */
} hdr_t;

typedef struct req {
    int           is_send;
    char         *buf;
    size_t        len;
    size_t        off;
    volatile int  done;
    struct ibv_mr *mr;
    struct req   *next;
} req_t;

typedef struct ux {            /* unexpected (arrived before receive was posted) */
    int        type;           /* M_EAGER, M_RTS, M_DATA0 */
    size_t     len, got;
    char      *data;
    uint64_t   sreq;
    int        complete;
    req_t     *waiter;         /* recv that matched a still-incomplete chunked message */
    struct ux *next;
} ux_t;

typedef struct ctrl { hdr_t h; struct ctrl *next; } ctrl_t;

#define TAG_RB   1   /* QP1 receive bounce buffer        */
#define TAG_SB   2   /* QP1 send bounce buffer           */
#define TAG_SREQ 3   /* RDMA write / QP2 send of a req   */
#define TAG_RREQ 4   /* QP2 receive into a user buffer   */
#define TAGMASK  7ULL

/* ------------------------------------------------------------------ */
static struct {
    const char *server, *dev;
    int port, scheme, key, test, rnr, credits, headroom, nsend, check, quick, prefetch;
    size_t min, max, eager, arena_mb;
} o = { NULL, "mlx5_0", 19515, S_PIN, K_AUTO, 2, 12, 256, 128, 256, 1, 0, 1,
        1, 4u << 20, 16384, 1024 };
/* headroom 128: control packets (CTS/FIN/CREDIT, at most ~2 per message of a
   64-message window) bypass credits; the spare receive buffers absorb them so
   that no RNR retry (which would distort timings) is triggered.              */

static struct {
    ibdev_t d;
    struct ibv_qp *qp1, *qp2;
    size_t bsz;                     /* bounce buffer size = header + eager */
    int    nrecv;                   /* credits advertised + headroom       */
    char  *rb, *sb;                 /* bounce buffer pools                 */
    struct ibv_mr *rb_mr, *sb_mr;
    uint32_t rb_lkey, sb_lkey;
    int   *sfree, nsfree;
    int    credits, pending_ret, credit_queued;
    struct ibv_mr *gmr;             /* address-space key (implicit or arena) */
    uint32_t glkey;
    int    keymode;
    char  *arena; size_t arena_sz, arena_off;
    req_t *sq_h, *sq_t;             /* sends waiting for resources  */
    req_t *pr_h, *pr_t;             /* posted, unmatched receives   */
    ux_t  *ux_h, *ux_t;             /* unexpected messages          */
    ctrl_t *cq_h, *cq_t;            /* control messages to send     */
    req_t *rx_req; ux_t *rx_ux;     /* chunked message in progress (basic) */
    /* registration cache (pin / xodp) */
    struct rce { char *a; size_t l; struct ibv_mr *mr; } *rc;
    int rc_n, rc_cap;
    /* statistics = evidence */
    uint64_t n_reg, n_hit, pinned_bytes, odp_reg_bytes, n_prefetch, n_prefetch_fail, n_ux, n_copy_bytes;
} G;

/* ------------------------------------------------------------------ */
/* memory for communication buffers                                    */
static void *pt_alloc(size_t len)
{
    len = (len + 4095) & ~(size_t)4095;
    if (G.keymode == K_ARENA) {
        if (G.arena_off + len > G.arena_sz) DIE("arena exhausted (%zu MB); use -A", o.arena_mb);
        void *p = G.arena + G.arena_off;
        G.arena_off += len;
        return p;
    }
    void *p;
    if (posix_memalign(&p, 4096, len)) DIE("posix_memalign(%zu)", len);
    return p;
}

static void setup_global_key(void)
{
    if (o.key == K_AUTO || o.key == K_IMPLICIT) {
        G.gmr = mr_reg_implicit(&G.d, 0);
        if (G.gmr) { G.keymode = K_IMPLICIT; G.glkey = G.gmr->lkey; return; }
        printf("INFO,implicit_odp_registration=FAILED,errno=%d,%s\n", errno, strerror(errno));
        if (o.key == K_IMPLICIT) DIE("implicit ODP requested (-k implicit) but not available");
    }
    /* arena substitute: reserve virtual memory, register once with explicit ODP */
    for (size_t mb = o.arena_mb; mb >= 64; mb /= 2) {
        size_t sz = mb << 20;
        void *p = mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (p == MAP_FAILED) continue;
        struct ibv_mr *mr = mr_reg(&G.d, p, sz, 1, 0);
        if (mr) {
            G.arena = p; G.arena_sz = sz; G.arena_off = 0; G.gmr = mr; G.glkey = mr->lkey;
            G.keymode = K_ARENA; G.odp_reg_bytes += sz; G.n_reg++;
            printf("INFO,arena_odp_mb=%zu\n", mb);
            return;
        }
        printf("INFO,arena_reg_failed_mb=%zu,%s\n", mb, strerror(errno));
        munmap(p, sz);
    }
    DIE("could not create any ODP key (implicit and arena both failed)");
}

/* registration cache for pin / xodp (the thing the paper removes) */
static struct ibv_mr *cache_reg(char *a, size_t l)
{
    for (int i = 0; i < G.rc_n; i++)
        if (G.rc[i].a <= a && a + l <= G.rc[i].a + G.rc[i].l) { G.n_hit++; return G.rc[i].mr; }
    int odp = (o.scheme == S_XODP);
    struct ibv_mr *mr = mr_reg(&G.d, a, l, odp, 1);
    if (!mr) DIE("registration of user buffer (%zu bytes, odp=%d) failed: %s", l, odp, strerror(errno));
    if (G.rc_n == G.rc_cap) {
        G.rc_cap = G.rc_cap ? 2 * G.rc_cap : 64;
        G.rc = realloc(G.rc, G.rc_cap * sizeof(*G.rc));
    }
    G.rc[G.rc_n].a = a; G.rc[G.rc_n].l = l; G.rc[G.rc_n].mr = mr; G.rc_n++;
    G.n_reg++;
    if (odp) G.odp_reg_bytes += l; else G.pinned_bytes += l;
    return mr;
}

/* per-message prefetch on the rendezvous path (paper: after RTS/CTS); -P disables */
static void prefetch(struct ibv_mr *mr, void *a, size_t l)
{
    if (!o.prefetch) return;
    G.n_prefetch++;
    if (mr_prefetch(&G.d, mr, a, l)) G.n_prefetch_fail++;
}

/* one-time prefetch of the pre-allocated eager buffers at init; -N disables.
   Kept separate from -P since job 34027 showed the two were confounded (D-025). */
static int prefetch_init_enabled = 1;
static void prefetch_at_init(struct ibv_mr *mr, void *a, size_t l)
{
    if (!prefetch_init_enabled) return;
    G.n_prefetch++;
    if (mr_prefetch(&G.d, mr, a, l)) G.n_prefetch_fail++;
}

/* ------------------------------------------------------------------ */
/* low-level posting                                                   */
static void post_recv_bounce(int i)
{
    struct ibv_sge s = { (uintptr_t)(G.rb + (size_t)i * G.bsz), (uint32_t)G.bsz, G.rb_lkey };
    struct ibv_recv_wr wr, *bad;
    memset(&wr, 0, sizeof(wr));
    wr.wr_id = ((uint64_t)i << 3) | TAG_RB; wr.sg_list = &s; wr.num_sge = 1;
    if (ibv_post_recv(G.qp1, &wr, &bad)) DIE("post_recv bounce: %s", strerror(errno));
}

static void post_send_wr(struct ibv_qp *qp, uint64_t id, void *a, size_t l, uint32_t lkey,
                         int opcode, uint64_t raddr, uint32_t rkey)
{
    struct ibv_sge s = { (uintptr_t)a, (uint32_t)l, lkey };
    struct ibv_send_wr wr, *bad;
    memset(&wr, 0, sizeof(wr));
    wr.wr_id = id; wr.sg_list = &s; wr.num_sge = 1;
    wr.opcode = opcode; wr.send_flags = IBV_SEND_SIGNALED;
    if (opcode == IBV_WR_RDMA_WRITE) { wr.wr.rdma.remote_addr = raddr; wr.wr.rdma.rkey = rkey; }
    if (ibv_post_send(qp, &wr, &bad)) DIE("ibv_post_send(op %d, %zu B): %s", opcode, l, strerror(errno));
}

/* send header (+payload copied) through a send bounce buffer on QP1 */
static void send_packet(int idx, hdr_t *h, const void *payload, size_t plen)
{
    char *b = G.sb + (size_t)idx * G.bsz;
    h->credits = (uint32_t)G.pending_ret;
    G.pending_ret = 0;
    memcpy(b, h, sizeof(*h));
    if (plen) { memcpy(b + sizeof(*h), payload, plen); G.n_copy_bytes += plen; }
    G.credits--;
    post_send_wr(G.qp1, ((uint64_t)idx << 3) | TAG_SB, b, sizeof(*h) + plen, G.sb_lkey, IBV_WR_SEND, 0, 0);
}

static int get_sb(void) { return G.nsfree ? G.sfree[--G.nsfree] : -1; }

static void queue_ctrl(int type, uint64_t sreq, uint64_t rreq, uint64_t raddr, uint32_t rkey)
{
    ctrl_t *c = calloc(1, sizeof(*c));
    c->h.type = (uint8_t)type; c->h.sreq = sreq; c->h.rreq = rreq; c->h.raddr = raddr; c->h.rkey = rkey;
    if (G.cq_t) G.cq_t->next = c; else G.cq_h = c;
    G.cq_t = c;
}

/* ------------------------------------------------------------------ */
/* queues                                                              */
static req_t *pop_posted(void)
{
    req_t *r = G.pr_h;
    if (r) { G.pr_h = r->next; if (!G.pr_h) G.pr_t = NULL; r->next = NULL; }
    return r;
}

static void push_ux(ux_t *u)
{
    G.n_ux++;
    if (G.ux_t) G.ux_t->next = u; else G.ux_h = u;
    G.ux_t = u;
}

/* receiver side: an RTS has been matched with receive request r */
static void rndv_match(req_t *r, size_t len, uint64_t sreq)
{
    if (len > r->len) DIE("message (%zu) larger than receive buffer (%zu)", len, r->len);
    r->len = len;
    if (o.scheme == S_PIN || o.scheme == S_XODP) {
        struct ibv_mr *mr = cache_reg(r->buf, len);
        if (o.scheme == S_XODP) prefetch(mr, r->buf, len);
        queue_ctrl(M_CTS, sreq, (uint64_t)(uintptr_t)r, (uint64_t)(uintptr_t)r->buf, mr->rkey);
    } else { /* optimal: post the USER buffer on the dedicated zero-copy QP, prefetch, then CTS */
        struct ibv_sge s = { (uintptr_t)r->buf, (uint32_t)len, G.glkey };
        struct ibv_recv_wr wr, *bad;
        memset(&wr, 0, sizeof(wr));
        wr.wr_id = (uint64_t)(uintptr_t)r | TAG_RREQ; wr.sg_list = &s; wr.num_sge = 1;
        if (ibv_post_recv(G.qp2, &wr, &bad)) DIE("post_recv qp2: %s", strerror(errno));
        prefetch(G.gmr, r->buf, len);
        queue_ctrl(M_CTS, sreq, (uint64_t)(uintptr_t)r, 0, 0);
    }
}

static void chunk_done_ux(ux_t *u)
{
    u->complete = 1;
    if (u->waiter) {
        memcpy(u->waiter->buf, u->data, u->len);
        G.n_copy_bytes += u->len;
        u->waiter->done = 1;
        free(u->data); free(u);
    }
}

/* ------------------------------------------------------------------ */
/* incoming packet on QP1                                              */
static void handle_incoming(char *b)
{
    hdr_t *h = (hdr_t *)b;
    char *pl = b + sizeof(hdr_t);
    G.credits += (int)h->credits;

    switch (h->type) {
    case M_EAGER: {
        req_t *r = pop_posted();
        if (r) {
            if (h->len > r->len) DIE("eager message larger than receive buffer");
            memcpy(r->buf, pl, h->len); G.n_copy_bytes += h->len; r->len = h->len; r->done = 1;
        } else {
            ux_t *u = calloc(1, sizeof(*u));
            u->type = M_EAGER; u->len = h->len; u->data = malloc(h->len ? h->len : 1);
            memcpy(u->data, pl, h->len); u->complete = 1;
            push_ux(u);
        }
        break;
    }
    case M_RTS: {
        req_t *r = pop_posted();
        if (r) rndv_match(r, h->len, h->sreq);
        else {
            ux_t *u = calloc(1, sizeof(*u));
            u->type = M_RTS; u->len = h->len; u->sreq = h->sreq; u->complete = 1;
            push_ux(u);
        }
        break;
    }
    case M_CTS: {                       /* sender side */
        req_t *s = (req_t *)(uintptr_t)h->sreq;
        if (o.scheme == S_PIN || o.scheme == S_XODP) {
            if (o.scheme == S_XODP) prefetch(s->mr, s->buf, s->len);
            post_send_wr(G.qp1, (uint64_t)(uintptr_t)s | TAG_SREQ, s->buf, s->len, s->mr->lkey,
                         IBV_WR_RDMA_WRITE, h->raddr, h->rkey);
            queue_ctrl(M_FIN, 0, h->rreq, 0, 0);   /* same QP => FIN arrives after the data */
        } else {
            prefetch(G.gmr, s->buf, s->len);
            post_send_wr(G.qp2, (uint64_t)(uintptr_t)s | TAG_SREQ, s->buf, s->len, G.glkey,
                         IBV_WR_SEND, 0, 0);
        }
        break;
    }
    case M_FIN:
        ((req_t *)(uintptr_t)h->rreq)->done = 1;
        break;
    case M_DATA0: {                     /* basic: first chunk of a packetized message */
        req_t *r = pop_posted();
        if (r) {
            if (h->len > r->len) DIE("packetized message larger than receive buffer");
            r->len = h->len;
            memcpy(r->buf, pl, h->clen); G.n_copy_bytes += h->clen; r->off = h->clen;
            if (r->off == r->len) r->done = 1; else G.rx_req = r;
        } else {
            ux_t *u = calloc(1, sizeof(*u));
            u->type = M_DATA0; u->len = h->len; u->data = malloc(h->len);
            memcpy(u->data, pl, h->clen); u->got = h->clen;
            push_ux(u);
            if (u->got == u->len) u->complete = 1; else G.rx_ux = u;
        }
        break;
    }
    case M_DATA:
        if (G.rx_req) {
            req_t *r = G.rx_req;
            memcpy(r->buf + r->off, pl, h->clen); G.n_copy_bytes += h->clen; r->off += h->clen;
            if (r->off == r->len) { r->done = 1; G.rx_req = NULL; }
        } else if (G.rx_ux) {
            ux_t *u = G.rx_ux;
            memcpy(u->data + u->got, pl, h->clen); u->got += h->clen;
            if (u->got == u->len) { G.rx_ux = NULL; chunk_done_ux(u); }
        } else DIE("DATA chunk without a message in progress");
        break;
    case M_CREDIT:
        break;
    default:
        DIE("unknown packet type %d", h->type);
    }
}

/* ------------------------------------------------------------------ */
/* progress engine                                                     */
static void progress_ctrl(void)
{
    while (G.cq_h) {                    /* control packets ignore credits (headroom covers them) */
        int idx = get_sb();
        if (idx < 0) return;
        ctrl_t *c = G.cq_h;
        G.cq_h = c->next; if (!G.cq_h) G.cq_t = NULL;
        if (c->h.type == M_CREDIT) G.credit_queued = 0;
        send_packet(idx, &c->h, NULL, 0);
        free(c);
    }
}

static void progress_sends(void)
{
    while (G.sq_h) {
        req_t *r = G.sq_h;
        if (r->len <= o.eager) {
            if (G.credits <= 0) return;
            int idx = get_sb(); if (idx < 0) return;
            hdr_t h; memset(&h, 0, sizeof(h));
            h.type = M_EAGER; h.len = r->len; h.clen = (uint32_t)r->len;
            send_packet(idx, &h, r->buf, r->len);
            r->done = 1;
        } else if (o.scheme == S_BASIC) {
            while (r->off < r->len) {
                if (G.credits <= 0) return;
                int idx = get_sb(); if (idx < 0) return;
                size_t cl = r->len - r->off; if (cl > o.eager) cl = o.eager;
                hdr_t h; memset(&h, 0, sizeof(h));
                h.type = r->off ? M_DATA : M_DATA0; h.len = r->len; h.clen = (uint32_t)cl;
                send_packet(idx, &h, r->buf + r->off, cl);
                r->off += cl;
            }
            r->done = 1;
        } else {
            if (G.credits <= 0) return;
            int idx = get_sb(); if (idx < 0) return;
            if (o.scheme == S_PIN || o.scheme == S_XODP) r->mr = cache_reg(r->buf, r->len);
            hdr_t h; memset(&h, 0, sizeof(h));
            h.type = M_RTS; h.len = r->len; h.sreq = (uint64_t)(uintptr_t)r;
            send_packet(idx, &h, NULL, 0);   /* request completes on RDMA write / QP2 send completion */
        }
        G.sq_h = r->next; if (!G.sq_h) G.sq_t = NULL;
        r->next = NULL;
    }
}

static void progress(void)
{
    struct ibv_wc wc[32];
    int n = ibv_poll_cq(G.d.cq, 32, wc);
    if (n < 0) DIE("ibv_poll_cq");
    for (int i = 0; i < n; i++) {
        if (wc[i].status != IBV_WC_SUCCESS)
            DIE("completion error: %s (opcode %d, tag %llu)", ibv_wc_status_str(wc[i].status),
                wc[i].opcode, (unsigned long long)(wc[i].wr_id & TAGMASK));
        uint64_t tag = wc[i].wr_id & TAGMASK;
        switch (tag) {
        case TAG_RB: {
            int idx = (int)(wc[i].wr_id >> 3);
            handle_incoming(G.rb + (size_t)idx * G.bsz);
            post_recv_bounce(idx);
            G.pending_ret++;
            break;
        }
        case TAG_SB:   G.sfree[G.nsfree++] = (int)(wc[i].wr_id >> 3); break;
        case TAG_SREQ:
        case TAG_RREQ: ((req_t *)(uintptr_t)(wc[i].wr_id & ~TAGMASK))->done = 1; break;
        default: DIE("bad wr_id tag");
        }
    }
    if (G.pending_ret >= o.credits / 4 && !G.credit_queued) {
        queue_ctrl(M_CREDIT, 0, 0, 0, 0);
        G.credit_queued = 1;
    }
    progress_ctrl();
    progress_sends();
}

/* ------------------------------------------------------------------ */
/* public mini API                                                     */
static void pt_isend(void *buf, size_t len, req_t *r)
{
    memset(r, 0, sizeof(*r));
    r->is_send = 1; r->buf = buf; r->len = len;
    if (G.sq_t) G.sq_t->next = r; else G.sq_h = r;
    G.sq_t = r;
    progress_ctrl();
    progress_sends();
}

static void pt_irecv(void *buf, size_t len, req_t *r)
{
    memset(r, 0, sizeof(*r));
    r->buf = buf; r->len = len;
    ux_t *u = G.ux_h;
    if (u) {
        G.ux_h = u->next; if (!G.ux_h) G.ux_t = NULL;
        if (u->len > len) DIE("unexpected message larger than receive buffer");
        r->len = u->len;
        if (u->type == M_RTS) { rndv_match(r, u->len, u->sreq); free(u); }
        else if (u->complete) {
            memcpy(buf, u->data, u->len); G.n_copy_bytes += u->len;
            r->done = 1; free(u->data); free(u);
        } else u->waiter = r;          /* chunked message still arriving */
        progress_ctrl();
        return;
    }
    if (G.pr_t) G.pr_t->next = r; else G.pr_h = r;
    G.pr_t = r;
}

static void pt_wait(req_t *r)            { while (!r->done) progress(); }
static void pt_waitall(req_t *r, int n)  { for (int i = 0; i < n; i++) pt_wait(&r[i]); }

/* ------------------------------------------------------------------ */
static void pt_init(void)
{
    ib_open(&G.d, o.dev, 8192);
    if ((o.scheme != S_PIN) && !odp_build_support()) DIE("binary built without ODP API; only -s pin works");
    G.keymode = K_NONE;
    if (o.scheme == S_BASIC || o.scheme == S_OPT) setup_global_key();

    G.bsz   = (sizeof(hdr_t) + o.eager + 63) & ~(size_t)63;
    G.nrecv = o.credits + o.headroom;
    size_t rbytes = G.bsz * G.nrecv, sbytes = G.bsz * o.nsend;

    if (o.scheme == S_PIN || o.scheme == S_XODP) {
        /* pre-registered, PINNED bounce buffers (MVAPICH2 vbufs) */
        if (posix_memalign((void **)&G.rb, 4096, rbytes) || posix_memalign((void **)&G.sb, 4096, sbytes)) DIE("alloc");
        memset(G.rb, 0, rbytes); memset(G.sb, 0, sbytes);
        G.rb_mr = mr_reg(&G.d, G.rb, rbytes, 0, 0);
        G.sb_mr = mr_reg(&G.d, G.sb, sbytes, 0, 0);
        if (!G.rb_mr || !G.sb_mr) DIE("bounce buffer registration failed: %s", strerror(errno));
        G.rb_lkey = G.rb_mr->lkey; G.sb_lkey = G.sb_mr->lkey;
        G.pinned_bytes += rbytes + sbytes; G.n_reg += 2;
    } else {
        /* pre-allocated at init, NOT pinned, covered by the address-space key (Fig. 8) */
        G.rb = pt_alloc(rbytes); G.sb = pt_alloc(sbytes);
        memset(G.rb, 0, rbytes); memset(G.sb, 0, sbytes);
        G.rb_lkey = G.sb_lkey = G.glkey;
        prefetch_at_init(G.gmr, G.rb, rbytes);
        prefetch_at_init(G.gmr, G.sb, sbytes);
    }
    G.sfree = malloc(sizeof(int) * o.nsend);
    for (int i = 0; i < o.nsend; i++) G.sfree[G.nsfree++] = o.nsend - 1 - i;

    G.qp1 = ib_create_rc_qp(&G.d, o.nsend + 256, G.nrecv);
    if (o.scheme == S_OPT) G.qp2 = ib_create_rc_qp(&G.d, 256, 256);
}

static int FD;

static void pt_connect(void)
{
    FD = oob_connect(o.server, o.port);
    srand48(getpid());
    uint32_t p1 = (uint32_t)lrand48() & 0xffffff, p2 = (uint32_t)lrand48() & 0xffffff;
    qp_info_t me[2], peer[2];
    memset(me, 0, sizeof(me));
    ib_qp_info(&G.d, G.qp1, p1, &me[0]);
    if (G.qp2) ib_qp_info(&G.d, G.qp2, p2, &me[1]);
    oob_xchg(FD, me, peer, sizeof(me));
    ib_qp_connect(&G.d, G.qp1, &peer[0], p1, o.rnr);
    if (G.qp2) ib_qp_connect(&G.d, G.qp2, &peer[1], p2, o.rnr);
    for (int i = 0; i < G.nrecv; i++) post_recv_bounce(i);
    G.credits = o.credits;              /* peer advertises `credits`, keeps `headroom` spare */
    oob_barrier(FD);
}

/* ------------------------------------------------------------------ */
/* OSU-style benchmarks                                                */
static int is_server;
#define WINDOW 64

static void stats_line(const char *kind, size_t size, double value, const odp_ctr_t *c0,
                       uint64_t reg0, uint64_t hit0, uint64_t copy0)
{
    odp_ctr_t c1;
    char cd[512];
    odp_ctr_read(G.d.name, &c1);
    odp_ctr_delta(c0, &c1, cd, sizeof(cd));
    printf("%s,%s,%s,%s,%zu,%.3f,%llu,%llu,%llu,%ld,%s\n", kind, sname[o.scheme], kname[G.keymode],
           is_server ? "server" : "client", size, value,
           (unsigned long long)(G.n_reg - reg0), (unsigned long long)(G.n_hit - hit0),
           (unsigned long long)(G.n_copy_bytes - copy0), proc_status_kb("VmPin"), cd);
    fflush(stdout);
}

static void bench_lat(char *sbuf, char *rbuf)
{
    printf("LAT_HEADER,scheme,key,role,size,latency_us,new_registrations,cache_hits,copied_bytes,vmpin_kb,odp_counters\n");
    req_t r;
    for (size_t s = o.min; s <= o.max; s *= 2) {
        int iters = s > 8192 ? 1000 : 10000, skip = s > 8192 ? 10 : 100;   /* OSU defaults */
        if (o.quick) { iters /= 10; skip = skip / 10 + 1; }
        odp_ctr_t c0; odp_ctr_read(G.d.name, &c0);
        uint64_t reg0 = G.n_reg, hit0 = G.n_hit, copy0 = G.n_copy_bytes;
        oob_barrier(FD);
        double t0 = 0;
        for (int i = 0; i < iters + skip; i++) {
            if (i == skip) t0 = now_us();
            if (!is_server) {
                pt_isend(sbuf, s, &r); pt_wait(&r);
                pt_irecv(rbuf, s, &r); pt_wait(&r);
            } else {
                pt_irecv(rbuf, s, &r); pt_wait(&r);
                pt_isend(sbuf, s, &r); pt_wait(&r);
            }
        }
        double lat = (now_us() - t0) / (2.0 * iters);
        stats_line("LAT", s, lat, &c0, reg0, hit0, copy0);
    }
}

static void bench_bw(char *sbuf, char *rbuf, char *ack)
{
    printf("BW_HEADER,scheme,key,role,size,MBps,new_registrations,cache_hits,copied_bytes,vmpin_kb,odp_counters\n");
    req_t r[WINDOW], a;
    for (size_t s = o.min; s <= o.max; s *= 2) {
        int iters = s > 8192 ? 20 : 100, skip = s > 8192 ? 2 : 10;          /* OSU defaults */
        if (o.quick) { iters = iters / 4 + 1; skip = 1; }
        odp_ctr_t c0; odp_ctr_read(G.d.name, &c0);
        uint64_t reg0 = G.n_reg, hit0 = G.n_hit, copy0 = G.n_copy_bytes;
        oob_barrier(FD);
        double t0 = 0;
        for (int i = 0; i < iters + skip; i++) {
            if (i == skip) t0 = now_us();
            if (!is_server) {
                for (int w = 0; w < WINDOW; w++) pt_isend(sbuf, s, &r[w]);
                pt_waitall(r, WINDOW);
                pt_irecv(ack, 4, &a); pt_wait(&a);
            } else {
                for (int w = 0; w < WINDOW; w++) pt_irecv(rbuf, s, &r[w]);
                pt_waitall(r, WINDOW);
                pt_isend(ack, 4, &a); pt_wait(&a);
            }
        }
        double el = now_us() - t0;
        stats_line("BW", s, (double)s * iters * WINDOW / el, &c0, reg0, hit0, copy0);
    }
}

/* correctness: every size, 3 rounds, full-buffer pattern check, echoed back */
static void validate(char *sbuf, char *rbuf)
{
    req_t r;
    long errors = 0, checked = 0;
    for (size_t s = o.min; s <= o.max; s *= 2)
        for (int k = 0; k < 3; k++) {
            unsigned char seed = (unsigned char)(s * 7 + k * 31);
            if (!is_server) {
                for (size_t i = 0; i < s; i++) sbuf[i] = (char)(seed + i * 13);
                pt_isend(sbuf, s, &r); pt_wait(&r);
                memset(rbuf, 0, s);
                pt_irecv(rbuf, s, &r); pt_wait(&r);
            } else {
                memset(rbuf, 0, s);
                pt_irecv(rbuf, s, &r); pt_wait(&r);
                memcpy(sbuf, rbuf, s);
                pt_isend(sbuf, s, &r); pt_wait(&r);
            }
            for (size_t i = 0; i < s; i++)
                if ((unsigned char)rbuf[i] != (unsigned char)(seed + i * 13)) errors++;
            checked += (long)s;
        }
    printf("VALIDATION,%s,%s,%s,bytes_checked=%ld,errors=%ld,%s\n", sname[o.scheme], kname[G.keymode],
           is_server ? "server" : "client", checked, errors, errors ? "FAIL" : "PASS");
}

static void usage(void)
{
    fprintf(stderr,
        "usage: proto_bench -s pin|xodp|basic|optimal [-c server] [-p port] [-d dev]\n"
        "       [-k auto|implicit|arena] [-t lat|bw|both] [-a min=1] [-b max=4M]\n"
        "       [-e eager_threshold=16384] [-C credits=256] [-r rnr_code=12]\n"
        "       [-A arena_mb=1024] [-P (no per-message prefetch)] [-N (no start-up prefetch of eager buffers)]\n"
        "       [-Q (quick)] [-V (skip validation)]\n");
    exit(2);
}

int main(int argc, char **argv)
{
    int c;
    while ((c = getopt(argc, argv, "s:c:p:d:k:t:a:b:e:C:r:A:PNQVh")) != -1) {
        switch (c) {
        case 's': o.scheme = !strcmp(optarg, "pin") ? S_PIN : !strcmp(optarg, "xodp") ? S_XODP :
                             !strcmp(optarg, "basic") ? S_BASIC : !strcmp(optarg, "optimal") ? S_OPT : -1;
                  if (o.scheme < 0) usage(); break;
        case 'c': o.server = optarg; break;
        case 'p': o.port = atoi(optarg); break;
        case 'd': o.dev = optarg; break;
        case 'k': o.key = !strcmp(optarg, "auto") ? K_AUTO : !strcmp(optarg, "implicit") ? K_IMPLICIT :
                          !strcmp(optarg, "arena") ? K_ARENA : -1;
                  if (o.key < 0) usage(); break;
        case 't': o.test = !strcmp(optarg, "lat") ? 0 : !strcmp(optarg, "bw") ? 1 : !strcmp(optarg, "both") ? 2 : -1;
                  if (o.test < 0) usage(); break;
        case 'a': o.min = strtoull(optarg, NULL, 0); break;
        case 'b': o.max = strtoull(optarg, NULL, 0); break;
        case 'e': o.eager = strtoull(optarg, NULL, 0); break;
        case 'C': o.credits = atoi(optarg); o.nsend = o.credits; break;
        case 'r': o.rnr = atoi(optarg); break;
        case 'A': o.arena_mb = strtoull(optarg, NULL, 0); break;
        case 'P': o.prefetch = 0; break;                 /* no per-message prefetch   */
        case 'N': prefetch_init_enabled = 0; break;      /* no start-up prefetch      */
        case 'Q': o.quick = 1; break;
        case 'V': o.check = 0; break;
        default: usage();
        }
    }
    if (o.min < 1 || o.max < o.min || o.credits < 8) usage();
    is_server = (o.server == NULL);
    setvbuf(stdout, NULL, _IOLBF, 0);

    double ti = now_us();
    pt_init();
    pt_connect();
    double init_us = now_us() - ti;

    char host[128] = "";
    gethostname(host, sizeof(host));
    printf("INFO,host=%s,role=%s,scheme=%s,key=%s,device=%s,fw=%s,eager=%zu,chunk=%zu,credits=%d,"
           "rnr_code=%d(%s ms),prefetch=%d,prefetch_init=%d,init_us=%.1f,implicit_cap_bit=%d\n",
           host, is_server ? "server" : "client", sname[o.scheme], kname[G.keymode], G.d.name, G.d.fw,
           o.eager, o.eager, o.credits, o.rnr, rnr_code_to_ms(o.rnr), o.prefetch, prefetch_init_enabled,
           init_us, G.d.odp_implicit_bit);

    char *sbuf = pt_alloc(o.max), *rbuf = pt_alloc(o.max), *ack = pt_alloc(64);
    memset(sbuf, 'a', o.max); memset(rbuf, 0, o.max); memset(ack, 0, 64);   /* OSU touches buffers */

    if (o.test == 0 || o.test == 2) bench_lat(sbuf, rbuf);
    if (o.test == 1 || o.test == 2) bench_bw(sbuf, rbuf, ack);
    if (o.check) validate(sbuf, rbuf);

    oob_barrier(FD);
    printf("SUMMARY,scheme=%s,key=%s,role=%s,registrations=%llu,cache_hits=%llu,cache_entries=%d,"
           "pinned_bytes=%llu,odp_registered_bytes=%llu,vmpin_kb=%ld,prefetches=%llu,prefetch_failures=%llu,"
           "unexpected_msgs=%llu,copied_bytes=%llu\n",
           sname[o.scheme], kname[G.keymode], is_server ? "server" : "client",
           (unsigned long long)G.n_reg, (unsigned long long)G.n_hit, G.rc_n,
           (unsigned long long)G.pinned_bytes, (unsigned long long)G.odp_reg_bytes, proc_status_kb("VmPin"),
           (unsigned long long)G.n_prefetch, (unsigned long long)G.n_prefetch_fail,
           (unsigned long long)G.n_ux, (unsigned long long)G.n_copy_bytes);
    printf("DONE\n");
    return 0;
}
