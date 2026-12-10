#!/bin/sh
# build.sh [--j2 <e2j2* folder>] [--j3 <e2j3* folder>]  - build the two-page PDF on the cluster login node.
# Reads raw results only; writes to /home/student4/BT2024105/paper_build (outside ext_clone).
set -eu
here=$(cd "$(dirname "$0")" && pwd -P)
B=/home/student4/BT2024105/paper_build
RES=/home/student4/.pbs_route/output/odp_results
mkdir -p "$B/gen"
cp "$here/main.tex" "$here/make_assets.py" "$B/"
cd "$B"
python3 -B make_assets.py "$RES" gen "$@"
for pass in 1 2; do pdflatex -interaction=nonstopmode -halt-on-error main.tex > pdflatex.out 2>&1 || { tail -30 pdflatex.out; exit 1; }; done
pdfinfo main.pdf | grep Pages
grep -E "Overfull|undefined" main.log | head -10 || true
pdftoppm -r 80 -png main.pdf page
