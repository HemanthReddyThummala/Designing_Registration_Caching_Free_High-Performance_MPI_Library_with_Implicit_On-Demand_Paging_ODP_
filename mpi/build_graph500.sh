#!/bin/bash
#==============================================================================
# mpi/build_graph500.sh - build the official Graph500 reference code (MPI,
#                         release graph500-3.0.0) with our ODP-patched MVAPICH2
#                         (paper Sec. V-C, Fig. 12: Graph500 BFS)
#
#   bash mpi/build_graph500.sh [WORKDIR]      (default WORKDIR: <repo>/../mpi_work)
#
# Why 3.0.0: its BFS uses the AML active-message layer, which aggregates
# messages per node ("root processes per node receive random messages from other
# processes", paper Sec. V-C). Login node, student4, writes only WORKDIR/graph500.
# The binaries are copied to WORKDIR/graph500/bin (umask-readable for the PBS
# job account; no permission changes).
# Build only the BFS kernel (graph500_reference_bfs), as in the paper.
#==============================================================================
set -eu
REPO=$(cd "$(dirname "$0")/.." && pwd -P)
WORK=${1:-$(cd "$REPO/.." && pwd -P)/mpi_work}
case "$WORK" in
    /home/student4/BT2024105/*) ;;
    *) echo "ERROR: WORKDIR must be inside /home/student4/BT2024105 (got $WORK)"; exit 1 ;;
esac
MPI=$WORK/install
[ -x "$MPI/bin/mpicc" ] || { echo "ERROR: $MPI/bin/mpicc missing - build MVAPICH2 first"; exit 1; }
TAG=graph500-3.0.0
URL=https://github.com/graph500/graph500/archive/refs/tags/$TAG.tar.gz

mkdir -p "$WORK/graph500"
cd "$WORK/graph500"
if [ ! -f "$TAG.tar.gz" ]; then
    curl -sSfL -m 300 -o "$TAG.tar.gz.part" "$URL"
    mv "$TAG.tar.gz.part" "$TAG.tar.gz"
    sha256sum "$TAG.tar.gz" > "$TAG.tar.gz.sha256"
    echo "downloaded $TAG.tar.gz ($(wc -c < "$TAG.tar.gz") bytes), sha256 recorded:"
    cat "$TAG.tar.gz.sha256"
fi
sha256sum -c "$TAG.tar.gz.sha256" || { echo "ERROR: tarball changed since first download"; exit 1; }
rm -rf "graph500-$TAG"
tar -xzf "$TAG.tar.gz"
cd "graph500-$TAG/src"
# -fcommon is not needed for gcc 4.8 (it is the default there); keep the
# reference flags, only point MPICC to our MPI
nice -n 19 make MPICC="$MPI/bin/mpicc" graph500_reference_bfs > "$WORK/graph500/build.log" 2>&1 \
    || { tail -30 "$WORK/graph500/build.log"; echo "ERROR: Graph500 build failed"; exit 1; }
rm -rf "$WORK/graph500/bin"; mkdir -p "$WORK/graph500/bin"
cp graph500_reference_bfs "$WORK/graph500/bin/"
ls -l "$WORK/graph500/bin"
echo "GRAPH500 BUILD OK"
