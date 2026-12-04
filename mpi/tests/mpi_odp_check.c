/*
 * mpi_odp_check.c - MPI-level correctness test for the ODP-patched MVAPICH2.
 *
 * 2 ranks (one per node). For every message size 1 B .. 4 MB:
 *   1. blocking ping-pong with a full-buffer pattern check in both directions,
 *      using a FRESH buffer per size (new pages -> ODP page faults on first use),
 *   2. a window of 16 non-blocking messages (Isend/Irecv) into 16 distinct
 *      buffers, all checked,
 *   3. an "unexpected" message: rank 0 sends before rank 1 posts the receive.
 * Prints one CHECK line per size and a final MPI_ODP_CHECK PASS/FAIL line.
 * The eager/rendezvous path and the ODP mode are chosen by MVAPICH2 env vars
 * (MV2_ODP_MODE, MV2_RNDV_PROTOCOL, ...) set by the job script.
 */
#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIN 16
#define MAXSZ (4 << 20)

static void fill(unsigned char *b, size_t n, unsigned seed)
{
    for (size_t i = 0; i < n; i++) b[i] = (unsigned char)(seed + i * 131u + (i >> 12));
}

static long check(const unsigned char *b, size_t n, unsigned seed)
{
    long bad = 0;
    for (size_t i = 0; i < n; i++)
        if (b[i] != (unsigned char)(seed + i * 131u + (i >> 12))) bad++;
    return bad;
}

int main(int argc, char **argv)
{
    int rank, size;
    char host[MPI_MAX_PROCESSOR_NAME];
    int hl;
    MPI_Init(&argc, &argv);
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);
    MPI_Get_processor_name(host, &hl);
    if (size != 2) {
        if (rank == 0) fprintf(stderr, "needs exactly 2 ranks\n");
        MPI_Abort(MPI_COMM_WORLD, 2);
    }
    printf("RANK %d on %s\n", rank, host);
    fflush(stdout);

    long total_bad = 0, total_bytes = 0;
    for (size_t n = 1; n <= MAXSZ; n *= 2) {
        long bad = 0;
        unsigned seed = (unsigned)(n * 7 + 3);

        /* 1. ping-pong, fresh buffer per size */
        unsigned char *b = malloc(n);
        if (rank == 0) {
            fill(b, n, seed);
            MPI_Send(b, (int)n, MPI_BYTE, 1, 1, MPI_COMM_WORLD);
            memset(b, 0, n);
            MPI_Recv(b, (int)n, MPI_BYTE, 1, 2, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
            bad += check(b, n, seed);
        } else {
            memset(b, 0, n);
            MPI_Recv(b, (int)n, MPI_BYTE, 0, 1, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
            bad += check(b, n, seed);
            MPI_Send(b, (int)n, MPI_BYTE, 0, 2, MPI_COMM_WORLD);
        }
        total_bytes += (long)n;

        /* 2. window of non-blocking messages into distinct buffers */
        unsigned char *w[WIN];
        MPI_Request rq[WIN];
        size_t wn = n > (1 << 20) ? (1 << 20) : n;   /* cap window memory */
        for (int k = 0; k < WIN; k++) w[k] = malloc(wn);
        if (rank == 0) {
            for (int k = 0; k < WIN; k++) { fill(w[k], wn, seed + k); MPI_Isend(w[k], (int)wn, MPI_BYTE, 1, 10 + k, MPI_COMM_WORLD, &rq[k]); }
        } else {
            for (int k = 0; k < WIN; k++) { memset(w[k], 0, wn); MPI_Irecv(w[k], (int)wn, MPI_BYTE, 0, 10 + k, MPI_COMM_WORLD, &rq[k]); }
        }
        MPI_Waitall(WIN, rq, MPI_STATUSES_IGNORE);
        if (rank == 1) for (int k = 0; k < WIN; k++) { bad += check(w[k], wn, seed + k); total_bytes += (long)wn; }
        for (int k = 0; k < WIN; k++) free(w[k]);

        /* 3. unexpected message: send first, receiver posts after a barrier */
        if (rank == 0) {
            fill(b, n, seed + 99);
            MPI_Request r;
            MPI_Isend(b, (int)n, MPI_BYTE, 1, 3, MPI_COMM_WORLD, &r);
            MPI_Barrier(MPI_COMM_WORLD);
            MPI_Wait(&r, MPI_STATUS_IGNORE);
        } else {
            MPI_Barrier(MPI_COMM_WORLD);
            memset(b, 0, n);
            MPI_Recv(b, (int)n, MPI_BYTE, 0, 3, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
            bad += check(b, n, seed + 99);
            total_bytes += (long)n;
        }
        free(b);

        long allbad = 0;
        MPI_Allreduce(&bad, &allbad, 1, MPI_LONG, MPI_SUM, MPI_COMM_WORLD);
        if (rank == 0) printf("CHECK size=%zu errors=%ld\n", n, allbad);
        total_bad += allbad;
    }
    long allbytes = 0;
    MPI_Reduce(&total_bytes, &allbytes, 1, MPI_LONG, MPI_SUM, 1, MPI_COMM_WORLD);
    if (rank == 0) printf("MPI_ODP_CHECK errors=%ld %s\n", total_bad, total_bad ? "FAIL" : "PASS");
    if (rank == 1) printf("MPI_ODP_CHECK bytes_checked_rank1=%ld\n", allbytes);
    fflush(stdout);
    MPI_Finalize();
    return total_bad ? 1 : 0;
}
