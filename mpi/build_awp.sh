#!/bin/bash
#==============================================================================
# mpi/build_awp.sh - build the CPU version of AWP-ODC-OS (open-source AWP-ODC,
#                    HPGeoC, BSD-2) with our ODP-patched MVAPICH2
#                    (paper Sec. V-C / Fig. 12: AWP-ODC)
#
#   bash mpi/build_awp.sh [WORKDIR]       (default WORKDIR: <repo>/../mpi_work)
#
# The public master branch is GPU-only (CUDA); the develop branch (pinned commit
# below, 2018-05-29) contains the CPU code (C++11, MPI + OpenMP, "vanilla"
# kernels). We compile exactly the file list and flags of its SConscript /
# SConstruct for kernels=vanilla parallel=mpi+omp (SCons is not installed):
#   -std=c++11 -O3 -march=native -fopenmp -DAWP_USE_MPI -DALIGNMENT=64 -lm
# NOTE: this is the same code family as the paper's AWP-ODC but not the paper's
# (closed, 3-D decomposed) CPU version - see DECISIONS D-030.
#==============================================================================
set -eu
REPO=$(cd "$(dirname "$0")/.." && pwd -P)
WORK=${1:-$(cd "$REPO/.." && pwd -P)/mpi_work}
case "$WORK" in
    /home/student4/BT2024105/*) ;;
    *) echo "ERROR: WORKDIR must be inside /home/student4/BT2024105 (got $WORK)"; exit 1 ;;
esac
MPI=$WORK/install
[ -x "$MPI/bin/mpicxx" ] || { echo "ERROR: $MPI/bin/mpicxx missing - build MVAPICH2 first"; exit 1; }
SHA=436cc9478a2bdba1941b869c679d77999b411611
URL=https://github.com/HPGeoC/awp-odc-os/archive/$SHA.tar.gz

mkdir -p "$WORK/awp"
cd "$WORK/awp"
if [ ! -f "awp-$SHA.tar.gz" ]; then
    curl -sSfL -m 300 -o "awp-$SHA.tar.gz.part" "$URL"
    mv "awp-$SHA.tar.gz.part" "awp-$SHA.tar.gz"
    sha256sum "awp-$SHA.tar.gz" > "awp-$SHA.tar.gz.sha256"
    echo "downloaded awp-$SHA.tar.gz ($(wc -c < "awp-$SHA.tar.gz") bytes), sha256 recorded:"
    cat "awp-$SHA.tar.gz.sha256"
fi
sha256sum -c "awp-$SHA.tar.gz.sha256" || { echo "ERROR: tarball changed since first download"; exit 1; }
rm -rf "awp-odc-os-$SHA"
tar -xzf "awp-$SHA.tar.gz"
cd "awp-odc-os-$SHA"

FLAGS="-O3 -march=native -fopenmp -DAWP_USE_MPI -DALIGNMENT=64 -I. -Isrc"
mkdir -p obj
: > "$WORK/awp/build.log"
for f in src/main.cpp src/util.cpp src/data/Grid.cpp src/data/Mesh.cpp src/data/Cerjan.cpp \
         src/io/OptionParser.cpp src/io/OutputWriter.cpp src/io/Sources.cpp \
         src/parallel/Mpi.cpp src/parallel/OpenMP.cpp src/kernels/cpu_vanilla.cpp \
         src/kernels/cpu_scb.cpp src/data/PatchDecomp.cpp src/data/Patch.cpp; do
    o=obj/$(echo "$f" | tr '/' '_').o
    echo "CXX $f" >> "$WORK/awp/build.log"
    nice -n 19 "$MPI/bin/mpicxx" -std=c++11 $FLAGS -c "$f" -o "$o" >> "$WORK/awp/build.log" 2>&1 \
        || { tail -40 "$WORK/awp/build.log"; echo "ERROR: compiling $f failed"; exit 1; }
done
echo "CC src/io/command.c" >> "$WORK/awp/build.log"
nice -n 19 "$MPI/bin/mpicc" $FLAGS -c src/io/command.c -o obj/src_io_command.c.o >> "$WORK/awp/build.log" 2>&1 \
    || { tail -40 "$WORK/awp/build.log"; echo "ERROR: compiling command.c failed"; exit 1; }
"$MPI/bin/mpicxx" -fopenmp obj/*.o -o pmcl3d -lm >> "$WORK/awp/build.log" 2>&1 \
    || { tail -40 "$WORK/awp/build.log"; echo "ERROR: link failed"; exit 1; }
rm -rf "$WORK/awp/bin"; mkdir -p "$WORK/awp/bin"
cp pmcl3d "$WORK/awp/bin/"
ls -l "$WORK/awp/bin"
echo "AWP BUILD OK"
