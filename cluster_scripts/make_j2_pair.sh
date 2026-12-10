#!/bin/sh
# make_j2_pair.sh computeAA computeBB - write a copy of the J2 job for another node pair.
# Run on the cluster login node. Writes outside ext_clone (keeps the tree clean). Submits nothing.
set -eu
[ $# = 2 ] || { echo "usage: $0 computeAA computeBB"; exit 2; }
for n in "$1" "$2"; do case $n in compute0[0-6]) ;; *) echo "not eligible: $n (compute00..compute06 only)"; exit 2 ;; esac; done
[ "$1" != "$2" ] || { echo "the two nodes must differ"; exit 2; }
src=$(cd "$(dirname "$0")" && pwd -P)/41_ext_e2_j2_regress_sweep.pbs
dir=/home/student4/BT2024105/job_scripts
mkdir -p "$dir"
out=$dir/41_ext_e2_j2_${1}_${2}.pbs
sed -e "s/^NODES=.*/NODES=\"$1 $2\"/" \
    -e "s/^#PBS -l select=.*/#PBS -l select=1:ncpus=20:mpiprocs=20:host=$1+1:ncpus=20:mpiprocs=20:host=$2/" "$src" > "$out"
grep -E "^#PBS -l select|^NODES=" "$out"
echo "wrote $out (NOT submitted)"
