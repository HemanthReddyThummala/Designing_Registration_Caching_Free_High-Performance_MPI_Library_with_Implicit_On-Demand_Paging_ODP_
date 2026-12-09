/* E2 correctness test: point-to-point data integrity around every power-of-two
 * size 4 KB .. 4 MB (+-1 byte and an odd size), so that whatever threshold the
 * calibration picks lies inside the tested region.  Runs with any even number
 * of ranks; ranks i and i+N/2 form a pair (inter-node when the first half of
 * the ranks is on node 0).  Every received byte is verified.
 * Output: "E2_CORRECTNESS errors=<n> PASS|FAIL tests=<m>" on rank 0. */
#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static long errors = 0, tests = 0;
static inline unsigned char pat(long i, int seed) { return (unsigned char) ((i * 131 + seed * 7 + (i >> 8)) & 0xff); }
static void fill(unsigned char *b, long n, int seed) { long i; for (i = 0; i < n; i++) b[i] = pat(i, seed); }
static void check(const unsigned char *b, long n, int seed, const char *what, long sz)
{
    long i; tests++;
    for (i = 0; i < n; i++)
        if (b[i] != pat(i, seed)) {
            errors++;
            fprintf(stderr, "ERROR %s size %ld: byte %ld = %u expected %u\n", what, sz, i, b[i], pat(i, seed));
            return;
        }
}

int main(int argc, char **argv)
{
    int rank, size, peer, k, w;
    long sizes[256]; int ns = 0; long maxsz = 4L * 1024 * 1024 + 8;
    unsigned char *s, *r;
    MPI_Status st;
    MPI_Init(&argc, &argv);
    MPI_Comm_rank(MPI_COMM_WORLD, &rank); MPI_Comm_size(MPI_COMM_WORLD, &size);
    if (size < 2 || (size & 1)) { if (!rank) printf("need an even number of ranks\n"); MPI_Finalize(); return 2; }
    peer = (rank + size / 2) % size;
    for (k = 12; k <= 22; k++) {                       /* 4 KB .. 4 MB */
        long p = 1L << k;
        sizes[ns++] = p - 1; sizes[ns++] = p; sizes[ns++] = p + 1;
    }
    sizes[ns++] = 0; sizes[ns++] = 1; sizes[ns++] = 100003; sizes[ns++] = 3000001;
    s = (unsigned char *) malloc(maxsz); r = (unsigned char *) malloc(maxsz);
    if (!s || !r) { fprintf(stderr, "malloc failed\n"); MPI_Abort(MPI_COMM_WORLD, 3); }

    for (k = 0; k < ns; k++) {
        long n = sizes[k]; int lowrank = rank < size / 2; int seed = (int) (n & 0x7fff);
        /* 1. blocking send/recv, both directions, receive buffer larger than the message */
        fill(s, n, seed + rank); memset(r, 0xee, maxsz);
        if (lowrank) { MPI_Send(s, (int) n, MPI_BYTE, peer, 1, MPI_COMM_WORLD);
                       MPI_Recv(r, (int) maxsz, MPI_BYTE, peer, 2, MPI_COMM_WORLD, &st); }
        else         { MPI_Recv(r, (int) maxsz, MPI_BYTE, peer, 1, MPI_COMM_WORLD, &st);
                       MPI_Send(s, (int) n, MPI_BYTE, peer, 2, MPI_COMM_WORLD); }
        { int cnt; MPI_Get_count(&st, MPI_BYTE, &cnt); tests++; if (cnt != n) { errors++; fprintf(stderr, "ERROR count %d != %ld\n", cnt, n); } }
        check(r, n, seed + peer, "sendrecv", n);
        if (r[n] != 0xee) { errors++; fprintf(stderr, "ERROR write beyond message at size %ld\n", n); }
        /* 2. simultaneous bidirectional Isend/Irecv */
        { MPI_Request q[2]; memset(r, 0xee, maxsz); fill(s, n, seed + 5 * rank);
          MPI_Irecv(r, (int) n, MPI_BYTE, peer, 3, MPI_COMM_WORLD, &q[0]);
          MPI_Isend(s, (int) n, MPI_BYTE, peer, 3, MPI_COMM_WORLD, &q[1]);
          MPI_Waitall(2, q, MPI_STATUSES_IGNORE); check(r, n, seed + 5 * peer, "isend/irecv", n); }
        /* 3. MPI_Sendrecv */
        memset(r, 0xee, maxsz); fill(s, n, seed + 9 * rank);
        MPI_Sendrecv(s, (int) n, MPI_BYTE, peer, 4, r, (int) n, MPI_BYTE, peer, 4, MPI_COMM_WORLD, &st);
        check(r, n, seed + 9 * peer, "sendrecv-call", n);
        /* 4. unexpected message: sender first, receiver delayed; wildcard receive */
        memset(r, 0xee, maxsz); fill(s, n, seed + 11 * rank);
        if (lowrank) { MPI_Send(s, (int) n, MPI_BYTE, peer, 5, MPI_COMM_WORLD); }
        else         { usleep(2000); MPI_Recv(r, (int) n, MPI_BYTE, MPI_ANY_SOURCE, MPI_ANY_TAG, MPI_COMM_WORLD, &st);
                       tests++; if (st.MPI_SOURCE != peer || st.MPI_TAG != 5) { errors++; fprintf(stderr, "ERROR wildcard status\n"); }
                       check(r, n, seed + 11 * peer, "unexpected+wildcard", n); }
        MPI_Barrier(MPI_COMM_WORLD);
    }
    /* 5. window of outstanding messages of different sizes (reordering of RTS/CTS) */
    for (w = 0; w < 3; w++) {
        enum { W = 6 };
        MPI_Request q[2 * W]; unsigned char *sb[W], *rb[W]; long n[W]; int i;
        for (i = 0; i < W; i++) { n[i] = 20000L + 150000L * (i * (w + 1) % 5) + 17 * i; sb[i] = malloc(n[i]); rb[i] = malloc(n[i]); fill(sb[i], n[i], rank * 3 + i + w); memset(rb[i], 0, n[i]); }
        for (i = 0; i < W; i++) MPI_Irecv(rb[i], (int) n[i], MPI_BYTE, peer, 100 + i, MPI_COMM_WORLD, &q[i]);
        for (i = W - 1; i >= 0; i--) MPI_Isend(sb[i], (int) n[i], MPI_BYTE, peer, 100 + i, MPI_COMM_WORLD, &q[W + i]);
        MPI_Waitall(2 * W, q, MPI_STATUSES_IGNORE);
        for (i = 0; i < W; i++) { check(rb[i], n[i], peer * 3 + i + w, "window", n[i]); free(sb[i]); free(rb[i]); }
    }
    /* 6. non-contiguous (vector) datatype: forces the pack/unpack rendezvous path */
    { MPI_Datatype vt; int blk = 1000, cnt, stride = 1500; long nb;
      for (cnt = 20; cnt <= 700; cnt = cnt * 3 + 1) {
          nb = (long) blk * cnt;
          MPI_Type_vector(cnt, blk, stride, MPI_BYTE, &vt); MPI_Type_commit(&vt);
          memset(s, 0, maxsz); memset(r, 0, maxsz);
          { int c; for (c = 0; c < cnt; c++) fill(s + (long) c * stride, blk, rank + c); }
          MPI_Sendrecv(s, 1, vt, peer, 6, r, 1, vt, peer, 6, MPI_COMM_WORLD, &st);
          { int c; for (c = 0; c < cnt; c++) check(r + (long) c * stride, blk, peer + c, "vector", nb); }
          MPI_Type_free(&vt);
      } }
    { long tot_err = 0, tot_tests = 0;
      MPI_Reduce(&errors, &tot_err, 1, MPI_LONG, MPI_SUM, 0, MPI_COMM_WORLD);
      MPI_Reduce(&tests, &tot_tests, 1, MPI_LONG, MPI_SUM, 0, MPI_COMM_WORLD);
      if (!rank) printf("E2_CORRECTNESS errors=%ld %s tests=%ld ranks=%d\n", tot_err, tot_err ? "FAIL" : "PASS", tot_tests, size); }
    free(s); free(r);
    MPI_Finalize();
    return errors != 0;
}
