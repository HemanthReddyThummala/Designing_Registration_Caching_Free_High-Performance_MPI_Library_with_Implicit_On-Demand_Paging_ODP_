#!/bin/bash
#==============================================================================
# build.sh - compile the reproduction programs
#
#     bash build.sh [OUTPUT_DIR]          (default OUTPUT_DIR = ./bin)
#
# The PBS jobs call it with their own results folder (results/<name>_<JOBID>/bin)
# so that two jobs never overwrite each other's programs.
#
# It looks at the InfiniBand header files on THIS machine, switches on the
# matching code paths (-DHAVE_...), and compiles with the system gcc.
# Nothing is installed. Exit status: 0 = OK, 1 = build failed (log printed).
#==============================================================================
cd "$(dirname "$0")" || exit 1
BIN="${1:-bin}"
mkdir -p "$BIN" || exit 1
LOG="$BIN/build.log"
INC=/usr/include/infiniband

if [ ! -f $INC/verbs.h ]; then
    echo "BUILD FAILED: $INC/verbs.h not found (libibverbs development headers missing)" | tee "$LOG"
    exit 1
fi

has() { grep -q -w "$1" $INC/verbs.h $INC/verbs_exp.h 2>/dev/null; }

DEFS=""
[ -f $INC/verbs_exp.h ]                                        && DEFS="$DEFS -DHAVE_VERBS_EXP"
has ibv_exp_query_device && has IBV_EXP_DEVICE_ATTR_ODP        && DEFS="$DEFS -DHAVE_EXP_QUERY"
has IBV_EXP_DEVICE_ATTR_RESERVED_2                             && DEFS="$DEFS -DHAVE_EXP_ATTR_RESERVED_2"
has IBV_EXP_DEVICE_ATTR_RESERVED                               && DEFS="$DEFS -DHAVE_EXP_ATTR_RESERVED"
has IBV_EXP_ODP_SUPPORT_IMPLICIT                               && DEFS="$DEFS -DHAVE_EXP_ODP_IMPLICIT_BIT"
has odp_mr_max_size                                            && DEFS="$DEFS -DHAVE_EXP_ODP_MAX_SIZE"
has ibv_exp_reg_mr && has IBV_EXP_ACCESS_ON_DEMAND             && DEFS="$DEFS -DHAVE_EXP_REG_MR"
has IBV_EXP_IMPLICIT_MR_SIZE                                   && DEFS="$DEFS -DHAVE_EXP_IMPLICIT_MR_SIZE"
has ibv_exp_prefetch_mr && has IBV_EXP_PREFETCH_WRITE_ACCESS   && DEFS="$DEFS -DHAVE_EXP_PREFETCH"
grep -q -w IBV_ACCESS_ON_DEMAND $INC/verbs.h 2>/dev/null       && DEFS="$DEFS -DHAVE_IBV_ACCESS_ON_DEMAND"
grep -q -w ibv_advise_mr $INC/verbs.h 2>/dev/null              && DEFS="$DEFS -DHAVE_IBV_ADVISE_MR"
grep -q -w IBV_ODP_SUPPORT_IMPLICIT $INC/verbs.h 2>/dev/null && grep -q -w ibv_query_device_ex $INC/verbs.h \
                                                               && DEFS="$DEFS -DHAVE_IBV_QUERY_DEVICE_EX_ODP"

CC=${CC:-gcc}
CFLAGS="-std=gnu99 -O2 -g -Wall -Wno-unused-function $DEFS"
{
  echo "date     : $(date)"
  echo "host     : $(hostname)"
  echo "compiler : $($CC --version | head -1)"
  echo "flags    : $CFLAGS"
  echo "output   : $BIN"
} > "$LOG"

ok=1
for prog in verbs_pingpong proto_bench prefetch_diag; do
    if $CC $CFLAGS -o "$BIN/$prog" src/$prog.c src/odp_common.c -libverbs -lrt >> "$LOG" 2>&1; then
        echo "built $BIN/$prog" | tee -a "$LOG"
    else
        echo "BUILD FAILED: $prog" | tee -a "$LOG"
        ok=0
    fi
done
echo "feature flags:$DEFS"
if [ $ok = 1 ]; then
    echo "BUILD OK"
else
    echo "BUILD FAILED - full log follows"; cat "$LOG"; exit 1
fi
