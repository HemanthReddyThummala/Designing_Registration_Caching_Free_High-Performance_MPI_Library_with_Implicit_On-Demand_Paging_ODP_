/*
 * mpi_pairs_check.c - multi-pair MPI data check for the prefetch micro-benchmark
 * (job 32, D-042). N ranks (N even); rank i < N/2 pairs with rank i + N/2, so
 * with block placement every pair crosses the network. All pairs run at the
 * same time. For every rendezvous size 16 KB .. 4 MB:
 *   1. ping-pong with a full-buffer pattern check in both directions, FRESH
 *      buffers per size (new pages -> ODP page faults / prefetches on first use),
 *   2. a window of 8 non-blocking messages into 8 distinct buffers, all checked.
 * Prints one PAIRS_CHECK line per size and a final MPI_PAIRS_CHECK PASS/FAIL.
 */
#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIN 8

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
    int rank, size, peer, lower;
    long total = 0;
    MPI_Init(&argc, &argv);
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);
    if (size < 2 || size % 2) {
        if (rank == 0) printf("MPI_PAIRS_CHECK FAIL: needs an even number of ranks (got %d)\n", size);
        MPI_Finalize();
        return 1;
    }
    lower = rank < size / 2;
    peer = lower ? rank + size / 2 : rank - size / 2;
    for (size_t n = 16384; n <= (4u << 20); n *= 2) {
        long bad = 0, allbad = 0;
        unsigned char *b = malloc(n);
        unsigned char *w[WIN];
        MPI_Request rq[WIN];
        if (!b) MPI_Abort(MPI_COMM_WORLD, 2);
        /* 1. ping-pong, fresh buffer */
        if (lower) {
            fill(b, n, (unsigned) (rank + n));
            MPI_Send(b, (int) n, MPI_BYTE, peer, 1, MPI_COMM_WORLD);
            memset(b, 0, n);
            MPI_Recv(b, (int) n, MPI_BYTE, peer, 2, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
            bad += check(b, n, (unsigned) (peer + n + 7));
        } else {
            memset(b, 0, n);
            MPI_Recv(b, (int) n, MPI_BYTE, peer, 1, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
            bad += check(b, n, (unsigned) (peer + n));
            fill(b, n, (unsigned) (rank + n + 7));
            MPI_Send(b, (int) n, MPI_BYTE, peer, 2, MPI_COMM_WORLD);
        }
        /* 2. window of WIN messages into distinct buffers */
        for (int k = 0; k < WIN; k++) {
            w[k] = malloc(n);
            if (!w[k]) MPI_Abort(MPI_COMM_WORLD, 2);
            if (lower) { fill(w[k], n, (unsigned) (rank * 31 + k + n)); MPI_Isend(w[k], (int) n, MPI_BYTE, peer, 10 + k, MPI_COMM_WORLD, &rq[k]); }
            else { memset(w[k], 0, n); MPI_Irecv(w[k], (int) n, MPI_BYTE, peer, 10 + k, MPI_COMM_WORLD, &rq[k]); }
        }
        MPI_Waitall(WIN, rq, MPI_STATUSES_IGNORE);
        if (!lower)
            for (int k = 0; k < WIN; k++) bad += check(w[k], n, (unsigned) (peer * 31 + k + n));
        for (int k = 0; k < WIN; k++) free(w[k]);
        free(b);
        MPI_Allreduce(&bad, &allbad, 1, MPI_LONG, MPI_SUM, MPI_COMM_WORLD);
        if (rank == 0) printf("PAIRS_CHECK size=%zu pairs=%d errors=%ld\n", n, size / 2, allbad);
        total += allbad;
    }
    if (rank == 0) printf("MPI_PAIRS_CHECK %s errors=%ld ranks=%d\n", total ? "FAIL" : "PASS", total, size);
    MPI_Finalize();
    return total ? 1 : 0;
}
