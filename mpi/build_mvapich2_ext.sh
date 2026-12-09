#!/bin/bash
#==============================================================================
# mpi/build_mvapich2_ext.sh - EXTENSION build: MVAPICH2 2.3.7 + reproduction patches
# (mpi/patches/*.patch) + extension patches (mpi/patches_ext/*.patch)
#
#   [EXT_STAGE=B0|B1] bash mpi/build_mvapich2_ext.sh [WORKDIR]
#       default WORKDIR: <repo>/../mpi_work_ext   (NEVER .../mpi_work, the frozen install)
#       EXT_STAGE=B0: reproduction patches only (verification build); B1 (default): + extension patches
#
# Runs on the LOGIN node as student4 (it writes only inside WORKDIR, which must
# be inside /home/student4/BT2024105). No root, no system changes.
#
#   WORKDIR/src/mvapich2-2.3.7-1   official source (sha256-checked) kept as a
#                                  local git repo: commit "pristine" = tarball,
#                                  then our patches from mpi/patches/*.patch
#   WORKDIR/build                  out-of-tree build directory
#   WORKDIR/install                installation prefix (mpicc, mpiexec, libs)
#   WORKDIR/logs                   configure / make logs
#
# Re-running after a patch change only resets changed files to pristine and
# re-applies the patches, so `make` recompiles just those files.
#==============================================================================
set -eu
REPO=$(cd "$(dirname "$0")/.." && pwd -P)
WORK=${1:-$(cd "$REPO/.." && pwd -P)/mpi_work_ext}
STAGE=${EXT_STAGE:-B1}
case "$WORK" in */mpi_work|*/mpi_work/*|*/mpi_work_pf4|*/mpi_work_pf4/*) echo "ERROR: refusing to build into a reproduction work directory ($WORK)"; exit 1 ;; esac
case "$WORK" in *mpi_work_ext*) ;; *) echo "ERROR: WORKDIR must contain mpi_work_ext (got $WORK)"; exit 1 ;; esac
case "$STAGE" in B0|B1) ;; *) echo "ERROR: EXT_STAGE must be B0 or B1"; exit 1 ;; esac
case "$WORK" in
    /home/student4/BT2024105/*) ;;
    *) echo "ERROR: WORKDIR must be inside /home/student4/BT2024105 (got $WORK)"; exit 1 ;;
esac
VER=mvapich2-2.3.7-1
URL=https://mvapich.cse.ohio-state.edu/download/mvapich/mv2/$VER.tar.gz
SHA=fdd971cf36d6476d007b5d63d19414546ca8a2937b66886f24a1d9ca154634e4
JOBS=${JOBS:-6}

mkdir -p "$WORK/src" "$WORK/build" "$WORK/install" "$WORK/logs"
cd "$WORK/src"

# 1. source: download once, verify, extract, record pristine state in git
if [ ! -d "$VER/.git" ]; then
    [ -f "$VER.tar.gz" ] || curl -sSL -m 600 -o "$VER.tar.gz" "$URL"
    echo "$SHA  $VER.tar.gz" | sha256sum -c - || { echo "ERROR: checksum mismatch"; exit 1; }
    rm -rf "$VER"; tar -xzf "$VER.tar.gz"
    cd "$VER"
    git init -q
    git -c user.name=build -c user.email=build@localhost add -A
    git -c user.name=build -c user.email=build@localhost commit -q -m pristine
    git tag pristine
    cd ..
fi

# 2. patches: reset to pristine (only modified files change), apply ours
cd "$VER"
git reset -q --hard pristine
git clean -q -fd
n=0
PATCHES="$REPO/mpi/patches/*.patch"
[ "$STAGE" = B1 ] && PATCHES="$PATCHES $REPO/mpi/patches_ext/*.patch"
echo "stage $STAGE"
for p in $PATCHES; do
    [ -f "$p" ] || continue
    git apply --whitespace=nowarn "$p" || { echo "ERROR: patch $p does not apply"; exit 1; }
    echo "applied $(basename "$p")"; n=$((n+1))
done
echo "patches applied: $n"
git diff --stat pristine | tail -1

# 3. configure (InfiniBand gen2 channel; hydra launcher using PBS TM so that
#    remote processes are started through PBS, never through ssh).
#    PBS Pro's libpbs needs -lcrypto -lpthread at link time, otherwise hydra's
#    tm_init test fails and the PBS launcher is silently left out.
#    If the configure options change, the build directory is rebuilt from scratch.
CONF_ARGS="--prefix=$WORK/install --with-device=ch3:mrail --with-rdma=gen2 --with-pm=hydra --with-pbs=/opt/pbs --disable-mcast --enable-fortran=all"
CONF_ENV="CFLAGS=-O2 -g|LIBS=-lcrypto -lpthread"
STAMP="$CONF_ARGS|$CONF_ENV"
cd "$WORK/build"
if [ ! -f Makefile ] || [ "$(cat .nhpc_configure_stamp 2>/dev/null)" != "$STAMP" ]; then
    case "$WORK/build" in /home/student4/BT2024105/*/build) ;; *) echo "refusing to clean $WORK/build"; exit 1 ;; esac
    find "$WORK/build" -mindepth 1 -delete
    # shellcheck disable=SC2086
    "$WORK/src/$VER/configure" $CONF_ARGS CFLAGS="-O2 -g" LIBS="-lcrypto -lpthread" \
        > "$WORK/logs/configure.log" 2>&1 \
        || { echo "ERROR: configure failed - see $WORK/logs/configure.log"; tail -30 "$WORK/logs/configure.log"; exit 1; }
    echo "$STAMP" > .nhpc_configure_stamp
    echo "configure OK"
    grep -E "checking for tm_init in -lpbs|checking bootstrap server" "$WORK/logs/configure.log" | head -3
fi

# 4. build + install (low priority: login node is shared)
nice -n 19 make -j "$JOBS" > "$WORK/logs/make.log" 2>&1 \
    || { echo "ERROR: make failed - see $WORK/logs/make.log"; grep -n -i "error" "$WORK/logs/make.log" | tail -20; exit 1; }
nice -n 19 make install > "$WORK/logs/install.log" 2>&1 \
    || { echo "ERROR: make install failed - see $WORK/logs/install.log"; tail -20 "$WORK/logs/install.log"; exit 1; }
echo "BUILD OK: $WORK/install/bin/mpicc"
"$WORK/install/bin/mpichversion" 2>/dev/null | head -5 || true
