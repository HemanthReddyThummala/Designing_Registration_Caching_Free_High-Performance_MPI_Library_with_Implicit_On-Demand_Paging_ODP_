/* odp_common.c - see odp_common.h */
#include "odp_common.h"

#include <errno.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <dirent.h>
#include <poll.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>

double now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e6 + ts.tv_nsec / 1e3;
}

/* ===================================================================== */
/*  Out-of-band TCP bootstrap                                            */
/* ===================================================================== */
static void full_write(int fd, const void *p, size_t n)
{
    const char *c = p;
    while (n) {
        ssize_t r = write(fd, c, n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) DIE("oob write failed: %s", strerror(errno));
        c += r; n -= (size_t)r;
    }
}

static void full_read(int fd, void *p, size_t n)
{
    char *c = p;
    while (n) {
        ssize_t r = read(fd, c, n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) DIE("oob read failed (peer gone?): %s", r == 0 ? "EOF" : strerror(errno));
        c += r; n -= (size_t)r;
    }
}

int oob_connect(const char *server_host, int port)
{
    int one = 1;
    if (server_host == NULL) {
        int ls = socket(AF_INET, SOCK_STREAM, 0);
        if (ls < 0) DIE("socket: %s", strerror(errno));
        setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        struct sockaddr_in a;
        memset(&a, 0, sizeof(a));
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        a.sin_port = htons((uint16_t)port);
        if (bind(ls, (struct sockaddr *)&a, sizeof(a)) < 0) DIE("bind port %d: %s", port, strerror(errno));
        if (listen(ls, 1) < 0) DIE("listen: %s", strerror(errno));
        struct pollfd pfd = { ls, POLLIN, 0 };
        int pr = poll(&pfd, 1, 180000);                 /* do not wait forever for a client */
        if (pr <= 0) DIE("no client connected to port %d within 180 s", port);
        int fd = accept(ls, NULL, NULL);
        if (fd < 0) DIE("accept: %s", strerror(errno));
        close(ls);
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        return fd;
    }

    char portstr[16];
    snprintf(portstr, sizeof(portstr), "%d", port);
    for (int attempt = 0; attempt < 120; attempt++) {      /* retry up to ~60 s */
        struct addrinfo hints, *res = NULL, *ai;
        memset(&hints, 0, sizeof(hints));
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(server_host, portstr, &hints, &res) != 0)
            DIE("cannot resolve host %s", server_host);
        for (ai = res; ai; ai = ai->ai_next) {
            int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
            if (fd < 0) continue;
            if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) {
                freeaddrinfo(res);
                setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
                return fd;
            }
            close(fd);
        }
        freeaddrinfo(res);
        usleep(500000);
    }
    DIE("could not connect to %s:%d", server_host, port);
    return -1;
}

void oob_xchg(int fd, const void *mine, void *theirs, size_t n)
{
    full_write(fd, mine, n);
    full_read(fd, theirs, n);
}

void oob_barrier(int fd)
{
    char a = 'b', b;
    oob_xchg(fd, &a, &b, 1);
}

/* ===================================================================== */
/*  InfiniBand device and queue pairs                                    */
/* ===================================================================== */
static void query_odp(ibdev_t *d)
{
    d->odp_known = 0;
    d->odp_implicit_bit = -1;
#if defined(HAVE_EXP_QUERY)
    struct ibv_exp_device_attr attr;
    memset(&attr, 0, sizeof(attr));
#  if defined(HAVE_EXP_ATTR_RESERVED_2)
    attr.comp_mask   = 0xffffffff;
    attr.comp_mask_2 = IBV_EXP_DEVICE_ATTR_RESERVED_2 - 1;
#  elif defined(HAVE_EXP_ATTR_RESERVED)
    attr.comp_mask   = IBV_EXP_DEVICE_ATTR_RESERVED - 1;
#  else
    attr.comp_mask   = IBV_EXP_DEVICE_ATTR_ODP;
#  endif
    if (ibv_exp_query_device(d->ctx, &attr) == 0 && (attr.comp_mask & IBV_EXP_DEVICE_ATTR_ODP)) {
        d->odp_known   = 1;
        d->odp_general = attr.odp_caps.general_odp_caps;
        d->odp_rc      = attr.odp_caps.per_transport_caps.rc_odp_caps;
#  if defined(HAVE_EXP_ODP_IMPLICIT_BIT)
        d->odp_implicit_bit = (d->odp_general & IBV_EXP_ODP_SUPPORT_IMPLICIT) ? 1 : 0;
#  endif
#  if defined(HAVE_EXP_ODP_MAX_SIZE)
        d->odp_max_mr = attr.odp_mr_max_size;
#  endif
    }
#elif defined(HAVE_IBV_QUERY_DEVICE_EX_ODP)
    struct ibv_device_attr_ex ax;
    memset(&ax, 0, sizeof(ax));
    if (ibv_query_device_ex(d->ctx, NULL, &ax) == 0) {
        d->odp_known   = 1;
        d->odp_general = ax.odp_caps.general_caps;
        d->odp_rc      = ax.odp_caps.per_transport_caps.rc_odp_caps;
        d->odp_implicit_bit = (d->odp_general & IBV_ODP_SUPPORT_IMPLICIT) ? 1 : 0;
    }
#endif
}

void ib_open(ibdev_t *d, const char *devname, int cq_size)
{
    memset(d, 0, sizeof(*d));
    int n = 0;
    struct ibv_device **list = ibv_get_device_list(&n);
    if (!list || n == 0) DIE("no RDMA devices found");
    struct ibv_device *dev = NULL;
    for (int i = 0; i < n; i++)
        if (!devname || strcmp(ibv_get_device_name(list[i]), devname) == 0) { dev = list[i]; break; }
    if (!dev) DIE("device %s not found", devname);
    snprintf(d->name, sizeof(d->name), "%s", ibv_get_device_name(dev));
    d->ctx = ibv_open_device(dev);
    ibv_free_device_list(list);
    if (!d->ctx) DIE("ibv_open_device: %s", strerror(errno));

    struct ibv_device_attr da;
    if (ibv_query_device(d->ctx, &da) == 0) snprintf(d->fw, sizeof(d->fw), "%s", da.fw_ver);

    d->port = 1;
    struct ibv_port_attr pa;
    if (ibv_query_port(d->ctx, d->port, &pa)) DIE("ibv_query_port failed");
    if (pa.state != IBV_PORT_ACTIVE) DIE("port %d of %s is not ACTIVE", d->port, d->name);
    d->lid = pa.lid;
    d->mtu = pa.active_mtu;

    d->pd = ibv_alloc_pd(d->ctx);
    if (!d->pd) DIE("ibv_alloc_pd: %s", strerror(errno));
    d->cq = ibv_create_cq(d->ctx, cq_size, NULL, NULL, 0);
    if (!d->cq) DIE("ibv_create_cq(%d): %s", cq_size, strerror(errno));
    query_odp(d);
}

struct ibv_qp *ib_create_rc_qp(ibdev_t *d, int max_send, int max_recv)
{
    struct ibv_qp_init_attr ia;
    memset(&ia, 0, sizeof(ia));
    ia.send_cq = d->cq;
    ia.recv_cq = d->cq;
    ia.qp_type = IBV_QPT_RC;
    ia.cap.max_send_wr  = max_send;
    ia.cap.max_recv_wr  = max_recv;
    ia.cap.max_send_sge = 1;
    ia.cap.max_recv_sge = 1;
    ia.cap.max_inline_data = 0;   /* never inline: HCA must read the buffer (as in the paper) */
    ia.sq_sig_all = 0;
    struct ibv_qp *qp = ibv_create_qp(d->pd, &ia);
    if (!qp) DIE("ibv_create_qp(send=%d recv=%d): %s", max_send, max_recv, strerror(errno));
    return qp;
}

void ib_qp_info(ibdev_t *d, struct ibv_qp *qp, uint32_t psn, qp_info_t *out)
{
    memset(out, 0, sizeof(*out));
    out->qpn = qp->qp_num;
    out->psn = psn & 0xffffff;
    out->lid = d->lid;
}

void ib_qp_connect(ibdev_t *d, struct ibv_qp *qp, const qp_info_t *rem,
                   uint32_t my_psn, int min_rnr_timer)
{
    struct ibv_qp_attr a;

    memset(&a, 0, sizeof(a));
    a.qp_state        = IBV_QPS_INIT;
    a.pkey_index      = 0;
    a.port_num        = d->port;
    a.qp_access_flags = IBV_ACCESS_LOCAL_WRITE | IBV_ACCESS_REMOTE_WRITE | IBV_ACCESS_REMOTE_READ;
    if (ibv_modify_qp(qp, &a, IBV_QP_STATE | IBV_QP_PKEY_INDEX | IBV_QP_PORT | IBV_QP_ACCESS_FLAGS))
        DIE("QP -> INIT failed: %s", strerror(errno));

    memset(&a, 0, sizeof(a));
    a.qp_state           = IBV_QPS_RTR;
    a.path_mtu           = d->mtu;
    a.dest_qp_num        = rem->qpn;
    a.rq_psn             = rem->psn;
    a.max_dest_rd_atomic = 1;
    a.min_rnr_timer      = (uint8_t)min_rnr_timer;
    a.ah_attr.is_global  = 0;
    a.ah_attr.dlid       = rem->lid;
    a.ah_attr.sl         = 0;
    a.ah_attr.src_path_bits = 0;
    a.ah_attr.port_num   = d->port;
    if (ibv_modify_qp(qp, &a, IBV_QP_STATE | IBV_QP_AV | IBV_QP_PATH_MTU | IBV_QP_DEST_QPN |
                              IBV_QP_RQ_PSN | IBV_QP_MAX_DEST_RD_ATOMIC | IBV_QP_MIN_RNR_TIMER))
        DIE("QP -> RTR failed: %s", strerror(errno));

    memset(&a, 0, sizeof(a));
    a.qp_state      = IBV_QPS_RTS;
    a.timeout       = 14;
    a.retry_cnt     = 7;
    a.rnr_retry     = 7;          /* 7 = retry forever on RNR NACK (needed with ODP) */
    a.sq_psn        = my_psn & 0xffffff;
    a.max_rd_atomic = 1;
    if (ibv_modify_qp(qp, &a, IBV_QP_STATE | IBV_QP_TIMEOUT | IBV_QP_RETRY_CNT |
                              IBV_QP_RNR_RETRY | IBV_QP_SQ_PSN | IBV_QP_MAX_QP_RD_ATOMIC))
        DIE("QP -> RTS failed: %s", strerror(errno));
}

const char *rnr_code_to_ms(int code)
{
    static const char *t[32] = {
        "655.36", "0.01", "0.02", "0.03", "0.04", "0.06", "0.08", "0.12",
        "0.16", "0.24", "0.32", "0.48", "0.64", "0.96", "1.28", "1.92",
        "2.56", "3.84", "5.12", "7.68", "10.24", "15.36", "20.48", "30.72",
        "40.96", "61.44", "81.92", "122.88", "163.84", "245.76", "327.68", "491.52" };
    return (code >= 0 && code < 32) ? t[code] : "?";
}

/* ===================================================================== */
/*  Memory registration                                                  */
/* ===================================================================== */
int odp_build_support(void)
{
#if defined(HAVE_EXP_REG_MR) || defined(HAVE_IBV_ACCESS_ON_DEMAND)
    return 1;
#else
    return 0;
#endif
}

struct ibv_mr *mr_reg(ibdev_t *d, void *addr, size_t len, int odp, int remote)
{
    if (!odp) {
        int acc = IBV_ACCESS_LOCAL_WRITE;
        if (remote) acc |= IBV_ACCESS_REMOTE_WRITE | IBV_ACCESS_REMOTE_READ;
        return ibv_reg_mr(d->pd, addr, len, acc);
    }
#if defined(HAVE_EXP_REG_MR)
    struct ibv_exp_reg_mr_in in;
    memset(&in, 0, sizeof(in));
    in.pd         = d->pd;
    in.addr       = addr;
    in.length     = len;
    in.exp_access = IBV_EXP_ACCESS_LOCAL_WRITE | IBV_EXP_ACCESS_ON_DEMAND;
    if (remote) in.exp_access |= IBV_EXP_ACCESS_REMOTE_WRITE | IBV_EXP_ACCESS_REMOTE_READ;
    return ibv_exp_reg_mr(&in);
#elif defined(HAVE_IBV_ACCESS_ON_DEMAND)
    int acc = IBV_ACCESS_LOCAL_WRITE | IBV_ACCESS_ON_DEMAND;
    if (remote) acc |= IBV_ACCESS_REMOTE_WRITE | IBV_ACCESS_REMOTE_READ;
    return ibv_reg_mr(d->pd, addr, len, acc);
#else
    (void)addr; (void)len; (void)remote;
    errno = ENOTSUP;
    return NULL;
#endif
}

struct ibv_mr *mr_reg_implicit(ibdev_t *d, int remote)
{
#if defined(HAVE_EXP_REG_MR)
    struct ibv_exp_reg_mr_in in;
    memset(&in, 0, sizeof(in));
    in.pd   = d->pd;
    in.addr = 0;
#  if defined(HAVE_EXP_IMPLICIT_MR_SIZE)
    in.length = IBV_EXP_IMPLICIT_MR_SIZE;
#  else
    in.length = SIZE_MAX;
#  endif
    in.exp_access = IBV_EXP_ACCESS_LOCAL_WRITE | IBV_EXP_ACCESS_ON_DEMAND;
    if (remote) in.exp_access |= IBV_EXP_ACCESS_REMOTE_WRITE | IBV_EXP_ACCESS_REMOTE_READ;
    errno = 0;
    return ibv_exp_reg_mr(&in);
#elif defined(HAVE_IBV_ACCESS_ON_DEMAND)
    int acc = IBV_ACCESS_LOCAL_WRITE | IBV_ACCESS_ON_DEMAND;
    if (remote) acc |= IBV_ACCESS_REMOTE_WRITE | IBV_ACCESS_REMOTE_READ;
    errno = 0;
    return ibv_reg_mr(d->pd, NULL, SIZE_MAX, acc);
#else
    (void)d; (void)remote;
    errno = ENOTSUP;
    return NULL;
#endif
}

int mr_prefetch(ibdev_t *d, struct ibv_mr *mr, void *addr, size_t len)
{
#if defined(HAVE_EXP_PREFETCH)
    (void)d;
    struct ibv_exp_prefetch_attr p;
    memset(&p, 0, sizeof(p));
    p.flags     = IBV_EXP_PREFETCH_WRITE_ACCESS;
    p.addr      = addr;
    p.length    = len;
    p.comp_mask = 0;
    return ibv_exp_prefetch_mr(mr, &p);
#elif defined(HAVE_IBV_ADVISE_MR)
    struct ibv_sge sge;
    sge.addr   = (uintptr_t)addr;
    sge.length = (uint32_t)len;
    sge.lkey   = mr->lkey;
    return ibv_advise_mr(d->pd, IBV_ADVISE_MR_ADVICE_PREFETCH_WRITE, 0, &sge, 1);
#else
    (void)d; (void)mr; (void)addr; (void)len;
    return ENOTSUP;
#endif
}

/* ===================================================================== */
/*  Evidence: ODP counters (sysfs) and pinned memory (/proc)             */
/* ===================================================================== */
static int interesting(const char *n)
{
    return strstr(n, "page") || strstr(n, "fault") || strstr(n, "invalid") ||
           strstr(n, "prefetch") || strstr(n, "odp");
}

void odp_ctr_read(const char *devname, odp_ctr_t *c)
{
    c->n = 0;
    const char *base = "/sys/class/infiniband_verbs";
    DIR *dir = opendir(base);
    if (!dir) return;
    struct dirent *e;
    char path[512], buf[128];
    while ((e = readdir(dir))) {
        if (strncmp(e->d_name, "uverbs", 6) != 0) continue;
        snprintf(path, sizeof(path), "%s/%s/ibdev", base, e->d_name);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        int match = fgets(buf, sizeof(buf), f) && strncmp(buf, devname, strlen(devname)) == 0;
        fclose(f);
        if (!match) continue;

        snprintf(path, sizeof(path), "%s/%s", base, e->d_name);
        DIR *d2 = opendir(path);
        if (!d2) break;
        struct dirent *f2;
        while ((f2 = readdir(d2)) && c->n < MAX_CTR) {
            if (!interesting(f2->d_name)) continue;
            char fp[600];
            snprintf(fp, sizeof(fp), "%s/%s", path, f2->d_name);
            FILE *ff = fopen(fp, "r");
            if (!ff) continue;
            long long v;
            if (fscanf(ff, "%lld", &v) == 1) {
                snprintf(c->name[c->n], sizeof(c->name[0]), "%s", f2->d_name);
                c->val[c->n++] = v;
            }
            fclose(ff);
        }
        closedir(d2);
        break;
    }
    closedir(dir);
}

void odp_ctr_delta(const odp_ctr_t *a, const odp_ctr_t *b, char *out, size_t outlen)
{
    size_t used = 0;
    out[0] = 0;
    for (int i = 0; i < b->n; i++)
        for (int j = 0; j < a->n; j++)
            if (strcmp(a->name[j], b->name[i]) == 0) {
                int w = snprintf(out + used, outlen - used, "%s%s=%lld",
                                 used ? ";" : "", b->name[i], b->val[i] - a->val[j]);
                if (w > 0 && (size_t)w < outlen - used) used += (size_t)w;
            }
    if (!used) snprintf(out, outlen, "none");
}

long proc_status_kb(const char *field)
{
    FILE *f = fopen("/proc/self/status", "r");
    if (!f) return -1;
    char line[256];
    long v = -1;
    size_t n = strlen(field);
    while (fgets(line, sizeof(line), f))
        if (strncmp(line, field, n) == 0 && line[n] == ':') { sscanf(line + n + 1, "%ld", &v); break; }
    fclose(f);
    return v;
}
