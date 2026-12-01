# Pinned Transvoxel lookup data

`TransvoxelTables.inc` is the unmodified `Transvoxel.cpp` from
Eric Lengyel's official [Transvoxel repository](https://github.com/EricLengyel/Transvoxel)
at commit `51a494f03c5b024cd153b596bcc7152eb3cc93a6`.
The adjacent LICENSE preserves its MIT terms and attribution.

The native adapter uses only the transition-cell lookup data. Canonical Terrain
continues to use its existing MC33 extractor. The tables do not alone establish
compatibility with MC33 ambiguous faces; boundary validation and safe refinement
are required before a mixed-resolution cohort is admitted.

Primary algorithm: Eric Lengyel, *Voxel-Based Terrain for Real-Time Virtual
Simulations*, 2010; [author's overview](https://transvoxel.org/).
