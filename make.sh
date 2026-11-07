#!/bin/bash
set -eu
cd -- "$(dirname -- "$0")"
c++ -std=c++11 -O2 -DOUTPUTEXP mesh.cpp CAD2D/RectRegion.cpp CAD2D/MeshRegion.cpp \
    CAD2D/MeshRegions.cpp CAD2D/util.cpp CAD2D/tinyxml2.cpp -o mesh-g
printf '%s\n' '[1/3] Generate wall/opening mesh and core geometry'
./mesh-g --boundary
printf '%s\n' '[2/3] Fill and recombine the core with Gmsh (log.gmsh)'
if ! gmsh lshape_core.geo -2 -algo del2d -format msh2 -o lshape_core.msh -v 4 > log.gmsh 2>&1; then
    cat log.gmsh >&2
    exit 1
fi
printf '%s\n' '[3/3] Merge meshes, assign boundaries and write Nektar++ XML'
./mesh-g --merge "$@"
