/*
 * odp_common.h - shared helpers for the Implicit-ODP reproduction.
 *
 *  - timing
 *  - out-of-band (TCP) bootstrap between the two processes
 *  - InfiniBand device / RC queue-pair setup
 *  - memory registration: pinned, explicit ODP, implicit ODP, prefetch
 *  - ODP page-fault counters from sysfs, pinned memory from /proc
 *
 * Supports both verbs flavours:
 *   - MLNX_OFED 4.x "experimental" verbs (ibv_exp_*), which our cluster has,
 *   - upstream rdma-core verbs (IBV_ACCESS_ON_DEMAND, ibv_advise_mr).
 * build.sh detects which names exist in the headers and sets HAVE_* flags.
 */
#ifndef ODP_COMMON_H
#define ODP_COMMON_H

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <infiniband/verbs.h>
#ifdef HAVE_VERBS_EXP
#include <infiniband/verbs_exp.h>
#endif

#define DIE(...) do { fprintf(stderr, "FATAL %s:%d: ", __FILE__, __LINE__); \
                      fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n");    \
                      fflush(stdout); exit(1); } while (0)

double now_us(void);

/* ---------- out-of-band TCP bootstrap ---------- */
/* server_host == NULL -> listen on port and accept one peer, else connect */
int  oob_connect(const char *server_host, int port);
void oob_xchg(int fd, const void *mine, void *theirs, size_t n);
void oob_barrier(int fd);

/* ---------- InfiniBand device ---------- */
typedef struct {
    struct ibv_context *ctx;
    struct ibv_pd      *pd;
    struct ibv_cq      *cq;
    int                 port;
    uint16_t            lid;
    enum ibv_mtu        mtu;
    char                name[64];
    char                fw[64];
    /* ODP capabilities (0 if unknown) */
    int                 odp_known;
    uint64_t            odp_general;      /* general ODP caps bits            */
    uint32_t            odp_rc;           /* RC per-transport ODP caps bits   */
    int                 odp_implicit_bit; /* 1 yes, 0 no, -1 unknown          */
    uint64_t            odp_max_mr;       /* 0 if not reported                */
} ibdev_t;

typedef struct {
    uint32_t qpn;
    uint32_t psn;
    uint16_t lid;
    uint16_t pad;
} qp_info_t;

void           ib_open(ibdev_t *d, const char *devname, int cq_size);
struct ibv_qp *ib_create_rc_qp(ibdev_t *d, int max_send, int max_recv);
void           ib_qp_info(ibdev_t *d, struct ibv_qp *qp, uint32_t psn, qp_info_t *out);
/* INIT -> RTR -> RTS. min_rnr_timer is the IB 5-bit code (1 = 0.01 ms, 12 = 0.64 ms ...) */
void           ib_qp_connect(ibdev_t *d, struct ibv_qp *qp, const qp_info_t *remote,
                             uint32_t my_psn, int min_rnr_timer);
const char    *rnr_code_to_ms(int code);

/* ---------- memory registration ---------- */
int            odp_build_support(void);   /* 1 if this binary was built with an ODP API */
/* odp=0: classic pinned registration; odp=1: explicit ODP registration */
struct ibv_mr *mr_reg(ibdev_t *d, void *addr, size_t len, int odp, int remote);
/* implicit ODP: one key for the whole address space; NULL if unsupported (errno set) */
struct ibv_mr *mr_reg_implicit(ibdev_t *d, int remote);
/* asynchronous best-effort prefetch hint; returns 0 on success */
int            mr_prefetch(ibdev_t *d, struct ibv_mr *mr, void *addr, size_t len);

/* ---------- evidence: ODP counters & pinned memory ---------- */
#define MAX_CTR 16
typedef struct {
    int       n;
    char      name[MAX_CTR][48];
    long long val[MAX_CTR];
} odp_ctr_t;
void odp_ctr_read(const char *devname, odp_ctr_t *c);
/* writes "name=delta;name=delta" (or "none") */
void odp_ctr_delta(const odp_ctr_t *a, const odp_ctr_t *b, char *out, size_t outlen);
long proc_status_kb(const char *field);   /* e.g. "VmPin", "VmLck", "VmRSS" */

#endif
