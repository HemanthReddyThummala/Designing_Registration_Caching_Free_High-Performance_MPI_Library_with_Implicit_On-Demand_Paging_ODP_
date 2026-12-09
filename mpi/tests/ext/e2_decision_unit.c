/* Unit test of the E2 (L1) decision, median and agreement logic.
 * No MPI, no cluster.  Build and run with mpi/tests/ext/run_e2_unit.sh, which
 * extracts ibv_ext_e2.h from mpi/patches_ext/0011-*.patch (single source). */
#include <stdio.h>
#include <math.h>
#include <limits.h>
#include "ibv_ext_e2.h"

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

#define LO (16L*1024)
#define HI (4L*1024*1024)
#define FB 4096L

static void mk(double *tc, double *tz, const double *ratio)   /* tz=100, tc=100*ratio */
{ int i; for (i = 0; i < E2_NSIZES; i++) { tz[i] = 100.0; tc[i] = 100.0 * ratio[i]; } }

static int use_r3(long n, long T) { return n <= T; }   /* Step 1.5 of Prepare_rndv */

int main(void)
{
    double tc[E2_NSIZES], tz[E2_NSIZES];
    int st; long T;

    /* U1: copy wins up to 256K, loses from 512K -> T = 256K */
    { double r[7] = {0.8, 0.8, 0.9, 0.95, 1.0, 1.2, 1.5}; mk(tc, tz, r);
      T = e2_decide(7, e2_sizes, tc, tz, 3.0, LO, HI, FB, &st);
      CHECK(st == E2_OK && T == 256L*1024); }
    /* margin edge: exactly +3% still wins, +3.01% loses */
    { double r[7] = {1.03, 1.03, 1.03, 1.03, 1.03, 1.03, 1.03}; mk(tc, tz, r);
      T = e2_decide(7, e2_sizes, tc, tz, 3.0, LO, HI, FB, &st);
      CHECK(st == E2_OK && T == 1024L*1024); }
    { double r[7] = {0.5, 0.5, 1.0301, 1.0, 1.0, 1.0, 1.0}; mk(tc, tz, r);
      T = e2_decide(7, e2_sizes, tc, tz, 3.0, LO, HI, FB, &st);
      CHECK(st == E2_OK && T == 32L*1024); }                 /* leading run stops at 64K */
    /* non-monotone: win, win, lose, win... -> stops at the first loss */
    { double r[7] = {0.9, 0.9, 1.5, 0.5, 0.5, 0.5, 0.5}; mk(tc, tz, r);
      T = e2_decide(7, e2_sizes, tc, tz, 3.0, LO, HI, FB, &st);
      CHECK(st == E2_OK && T == 32L*1024); }
    /* copy loses already at the smallest size -> original kept (not a failure) */
    { double r[7] = {2.0, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5}; mk(tc, tz, r);
      T = e2_decide(7, e2_sizes, tc, tz, 3.0, LO, HI, FB, &st);
      CHECK(st == E2_COPY_NEVER && T == FB); }
    /* copy wins everywhere -> largest measured size, never extrapolated */
    { double r[7] = {0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5}; mk(tc, tz, r);
      T = e2_decide(7, e2_sizes, tc, tz, 3.0, LO, HI, FB, &st);
      CHECK(st == E2_OK && T == 1024L*1024); }
    /* clamp */
    { double r[7] = {0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5}; mk(tc, tz, r);
      T = e2_decide(7, e2_sizes, tc, tz, 3.0, LO, 200L*1024, FB, &st);
      CHECK(st == E2_OK && T == 200L*1024);
      T = e2_decide(7, e2_sizes, tc, tz, 3.0, 2L*1024*1024, HI, FB, &st);
      CHECK(st == E2_OK && T == 2L*1024*1024); }
    /* invalid data -> BAD + fallback */
    { double r[7] = {0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5};
      mk(tc, tz, r); tc[3] = 0.0;
      T = e2_decide(7, e2_sizes, tc, tz, 3.0, LO, HI, FB, &st); CHECK(st == E2_BAD && T == FB);
      mk(tc, tz, r); tz[2] = -1.0;
      T = e2_decide(7, e2_sizes, tc, tz, 3.0, LO, HI, FB, &st); CHECK(st == E2_BAD && T == FB);
      mk(tc, tz, r); tc[1] = NAN;
      T = e2_decide(7, e2_sizes, tc, tz, 3.0, LO, HI, FB, &st); CHECK(st == E2_BAD && T == FB);
      mk(tc, tz, r); tz[0] = INFINITY;
      T = e2_decide(7, e2_sizes, tc, tz, 3.0, LO, HI, FB, &st); CHECK(st == E2_BAD && T == FB);
      mk(tc, tz, r);                                           /* sizes not ascending */
      { long bad[7] = {16384, 32768, 32768, 131072, 262144, 524288, 1048576};
        T = e2_decide(7, bad, tc, tz, 3.0, LO, HI, FB, &st); CHECK(st == E2_BAD && T == FB); }
      T = e2_decide(0, e2_sizes, tc, tz, 3.0, LO, HI, FB, &st); CHECK(st == E2_BAD && T == FB);
      T = e2_decide(7, e2_sizes, tc, tz, -1.0, LO, HI, FB, &st); CHECK(st == E2_BAD && T == FB);
      T = e2_decide(7, e2_sizes, tc, tz, 3.0, LO, 1L, FB, &st);  CHECK(st == E2_BAD && T == FB); }
    /* median */
    { double a[5] = {5, 1, 4, 2, 3}, b[4] = {4, 1, 3, 2}, c[1] = {7};
      CHECK(e2_median(a, 5) == 3.0); CHECK(e2_median(b, 4) == 2.5); CHECK(e2_median(c, 1) == 7.0);
      CHECK(e2_median(a, 0) < 0.0); }
    /* agreement: simulate N ranks, MIN-allreduce of the vectors */
    {
        int N = 20, r, k, bad_rank;
        for (bad_rank = -1; bad_rank < 3; bad_rank++) {          /* -1: none; 0/1/2: kind of fault */
            long red[3] = { LONG_MAX, LONG_MAX, LONG_MAX };
            for (r = 0; r < N; r++) {
                long v[3], t = 262144; int bad = 0;
                if (bad_rank == 0 && r == 7) t += 4096;            /* one rank deviates */
                if (bad_rank == 1 && r == 0) bad = 1;              /* failure flag */
                if (bad_rank == 2 && r == 19) t = FB;              /* another deviates */
                e2_agree_vector(t, bad, v);
                for (k = 0; k < 3; k++) if (v[k] < red[k]) red[k] = v[k];
            }
            CHECK(e2_agree_check(red) == (bad_rank == -1));
        }
    }
    /* sender/receiver consistency: identical T -> identical decision for every size;
     * different T -> disagreement exists (why the agreement step is mandatory) */
    {
        long n, Ts = 262144, Tr = 262144, Tx = 266240; int disagree = 0;
        for (n = 1; n <= 4L*1024*1024; n += 1021) {
            CHECK(use_r3(n, Ts) == use_r3(n, Tr));
            if (use_r3(n, Ts) != use_r3(n, Tx)) disagree++;
        }
        CHECK(use_r3(Ts, Ts) == 1 && use_r3(Ts + 1, Ts) == 0);   /* edge: n == T is copy, T+1 zero-copy */
        CHECK(disagree > 0);
    }
    printf("e2_decision_unit: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
