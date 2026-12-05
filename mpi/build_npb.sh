#!/bin/bash
#==============================================================================
# mpi/build_npb.sh - build the NAS Parallel Benchmarks 3.4.2 (MPI version) with
#                    our ODP-patched MVAPICH2 (paper Fig. 12 / 13 applications)
#
#   bash mpi/build_npb.sh [WORKDIR]       (default WORKDIR: <repo>/../mpi_work)
#
# Login node, student4, user space only. Writes only inside WORKDIR/npb.
# NPB 3.4 takes the number of processes at run time, so one binary per
# benchmark and class is enough: WORKDIR/npb/bin/<bm>.<class>.x
#   CLASSES (default "A B C"), BENCHMARKS (default "cg ep ft is mg lu sp bt")
# The tarball has no published checksum: its sha256 is recorded on the first
# download (npb/NPB3.4.2.tar.gz.sha256) and checked on every later run.
#==============================================================================
set -eu
REPO=$(cd "$(dirname "$0")/.." && pwd -P)
WORK=${1:-$(cd "$REPO/.." && pwd -P)/mpi_work}
case "$WORK" in
    /home/student4/BT2024105/*) ;;
    *) echo "ERROR: WORKDIR must be inside /home/student4/BT2024105 (got $WORK)"; exit 1 ;;
esac
MPI=$WORK/install
[ -x "$MPI/bin/mpif90" ] || { echo "ERROR: $MPI/bin/mpif90 missing - build MVAPICH2 first"; exit 1; }
VER=NPB3.4.2
URL=https://www.nas.nasa.gov/assets/npb/$VER.tar.gz
CLASSES=${CLASSES:-"A B C"}
BENCHMARKS=${BENCHMARKS:-"cg ep ft is mg lu sp bt"}

mkdir -p "$WORK/npb"
cd "$WORK/npb"
if [ ! -f "$VER.tar.gz" ]; then
    curl -sSfL -m 300 -o "$VER.tar.gz.part" "$URL"
    mv "$VER.tar.gz.part" "$VER.tar.gz"
    sha256sum "$VER.tar.gz" > "$VER.tar.gz.sha256"
    echo "downloaded $VER.tar.gz ($(wc -c < "$VER.tar.gz") bytes), sha256 recorded:"
    cat "$VER.tar.gz.sha256"
fi
sha256sum -c "$VER.tar.gz.sha256" || { echo "ERROR: tarball changed since first download"; exit 1; }
rm -rf "$VER"
tar -xzf "$VER.tar.gz"
cd "$VER/NPB3.4-MPI"

# Compatibility fix (documented in DECISIONS D-030): the cluster's gfortran 4.8.5
# has no intrinsic module ieee_arithmetic (gfortran >= 5). NPB uses it ONLY for
# ieee_is_nan() in the result verification. We drop the `use` line and replace
# ieee_is_nan(x) by the equivalent IEEE test (x /= x) (true only for NaN; valid
# because we compile without -ffast-math). Computation kernels are unchanged.
for f in CG/cg.f90 FT/ft.f90 MG/mg.f90 EP/verify.f90 LU/verify.f90 SP/verify.f90 BT/verify.f90; do
    sed -i -E -e '/use, intrinsic :: ieee_arithmetic/d' \
        -e 's/ieee_is_nan\(([A-Za-z_]+(\([A-Za-z]+\))?)\)/(\1 \/= \1)/g' "$f"
done
if grep -rn -i ieee_ --include=*.f90 . ; then echo "ERROR: ieee_ references left"; exit 1; fi

cat > config/make.def <<EOF
MPIFC = $MPI/bin/mpif90
FLINK = \$(MPIFC)
FMPI_LIB =
FMPI_INC =
FFLAGS = -O3 -mcmodel=medium
FLINKFLAGS = \$(FFLAGS)
MPICC = $MPI/bin/mpicc
CLINK = \$(MPICC)
CMPI_LIB =
CMPI_INC =
CFLAGS = -O3 -mcmodel=medium
CLINKFLAGS = \$(CFLAGS)
CC = cc -g
BINDIR = ../bin
RAND = randi8
EOF
: > config/suite.def
for b in $BENCHMARKS; do
    for c in $CLASSES; do echo "$b $c" >> config/suite.def; done
done
nice -n 19 make suite > "$WORK/npb/build.log" 2>&1 || { tail -30 "$WORK/npb/build.log"; echo "ERROR: NPB build failed"; exit 1; }
# The tarball's directories are mode 700, which the PBS job account cannot enter.
# Instead of changing permissions we copy the binaries into a NEW folder that is
# created with the normal umask (readable like mpi_work/install).
rm -rf "$WORK/npb/bin"; mkdir -p "$WORK/npb/bin"
cp bin/*.x "$WORK/npb/bin/"
ls -l "$WORK/npb/bin"
n=$(ls "$WORK/npb/bin"/*.x 2>/dev/null | wc -l)
echo "NPB BUILD OK: $n binaries in $WORK/npb/bin"
