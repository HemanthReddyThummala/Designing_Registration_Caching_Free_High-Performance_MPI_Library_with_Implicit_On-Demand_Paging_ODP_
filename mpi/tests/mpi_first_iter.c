/*
 * mpi_first_iter.c - MPI-level "first iteration" and "many buffers" test
 *                    for the ODP-patched MVAPICH2 (2 ranks, one per node).
 *
 * Part A (paper Fig. 6 at MPI level): for each size, REPS rounds of
 *   - malloc a FRESH send buffer (rank 0) and receive buffer (rank 1),
 *     touch it (the application wrote its data), then
 *   - time the FIRST ping-pong on it (registration or ODP page faults happen here),
 *   - time STEADY ping-pongs on the same buffer (ITERS, after it is warm),
 *   - free the buffers (pages go back to the OS, so the next round is fresh again).
 *   Prints:  FIRST size=<B> round=<r> first_us=<one-way> steady_us=<one-way avg>
 *
 * Part B (registration-cache pressure): NBUF distinct buffers of each size are
 *   used round-robin for ITERS ping-pongs. Pin-down must keep NBUF regions
 *   registered (or miss in its cache); implicit ODP registers nothing.
 *   Prints:  MULTIBUF size=<B> nbuf=<n> avg_us=<one-way avg>
 *
 * Latencies are one-way (round trip / 2), measured on rank 0.
 */
#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REPS 5
#define ITERS 50
#define NBUF 64

static double pingpong(unsigned char *b, int n, int rank, int iters)
{
    MPI_Barrier(MPI_COMM_WORLD);
    double t0 = MPI_Wtime();
    for (int i = 0; i < iters; i++) {
        if (rank == 0) {
            MPI_Send(b, n, MPI_BYTE, 1, 7, MPI_COMM_WORLD);
            MPI_Recv(b, n, MPI_BYTE, 1, 7, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
        } else {
            MPI_Recv(b, n, MPI_BYTE, 0, 7, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
            MPI_Send(b, n, MPI_BYTE, 0, 7, MPI_COMM_WORLD);
        }
    }
    return (MPI_Wtime() - t0) * 1e6 / (2.0 * iters);
}

int main(int argc, char **argv)
{
    int rank, size;
    MPI_Init(&argc, &argv);
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);
    if (size != 2) {
        if (rank == 0) fprintf(stderr, "needs exactly 2 ranks\n");
        MPI_Abort(MPI_COMM_WORLD, 2);
    }

    /* Part A: first iteration on fresh memory vs steady state */
    for (int n = 4096; n <= (4 << 20); n *= 2) {
        for (int r = 0; r < REPS; r++) {
            unsigned char *b = malloc((size_t)n);
            if (!b) MPI_Abort(MPI_COMM_WORLD, 3);
            memset(b, rank + r, (size_t)n);
            double first = pingpong(b, n, rank, 1);
            double steady = pingpong(b, n, rank, ITERS);
            if (rank == 0)
                printf("FIRST size=%d round=%d first_us=%.2f steady_us=%.2f\n", n, r, first, steady);
            free(b);
        }
        fflush(stdout);
    }

    /* Part B: NBUF distinct buffers used round-robin */
    for (int n = 4096; n <= (1 << 20); n *= 4) {
        unsigned char *bufs[NBUF];
        for (int k = 0; k < NBUF; k++) {
            bufs[k] = malloc((size_t)n);
            if (!bufs[k]) MPI_Abort(MPI_COMM_WORLD, 3);
            memset(bufs[k], k, (size_t)n);
        }
        for (int k = 0; k < NBUF; k++) pingpong(bufs[k], n, rank, 1);   /* warm-up pass */
        MPI_Barrier(MPI_COMM_WORLD);
        double t0 = MPI_Wtime();
        for (int i = 0; i < ITERS; i++)
            for (int k = 0; k < NBUF; k++) {
                if (rank == 0) {
                    MPI_Send(bufs[k], n, MPI_BYTE, 1, 8, MPI_COMM_WORLD);
                    MPI_Recv(bufs[k], n, MPI_BYTE, 1, 8, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
                } else {
                    MPI_Recv(bufs[k], n, MPI_BYTE, 0, 8, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
                    MPI_Send(bufs[k], n, MPI_BYTE, 0, 8, MPI_COMM_WORLD);
                }
            }
        double us = (MPI_Wtime() - t0) * 1e6 / (2.0 * ITERS * NBUF);
        if (rank == 0) printf("MULTIBUF size=%d nbuf=%d avg_us=%.2f\n", n, NBUF, us);
        for (int k = 0; k < NBUF; k++) free(bufs[k]);
        fflush(stdout);
    }

    if (rank == 0) printf("MPI_FIRST_ITER done\n");
    MPI_Finalize();
    return 0;
}
