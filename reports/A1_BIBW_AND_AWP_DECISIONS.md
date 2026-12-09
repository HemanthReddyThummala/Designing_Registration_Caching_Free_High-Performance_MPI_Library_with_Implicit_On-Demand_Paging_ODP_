# A1-bibw and AWP-ODC: resolved as documentation (D-049)

## A1-bibw — OSU bidirectional bandwidth: **not required by the paper; not measured**
- Paper Sec. V-B (text extracted from the PDF): "Figure 11 shows the MPI level point-to-point **uni-directional latency and bandwidth** performance", and Fig. 11 is titled "MPI Point-to-Point Latency and Bandwidth Experiments": panel (a) latency, panel (b) bandwidth. Bidirectional bandwidth appears nowhere in the paper.
- Our job 35390 measured exactly those two panels. The audit row A1-bibw is therefore **closed as "not part of the paper"**. It is recorded as **not measured / not reproduced because it is not a paper result**, not as a gap. No job.

## AWP-ODC (Fig. 12a/b, Fig. 13): **blocked — not reproduced**
- The paper gives no version, source or input for the AWP-ODC build it used, and the authors' MVAPICH2 and application builds are not public.
- Our available AWP-ODC-OS (CPU, develop branch) ran as a functional smoke test only (job 35268 etc.); results from a different code and input would not be a reproduction of the paper's AWP bar.
- Decision: record AWP as **blocked by unavailable original implementation/source**. No substitute workload is run for the comparison; job 22 and the AWP-ODC-SGT attempt are dropped. The existing AWP-ODC-OS smoke is described only as a functional check.
