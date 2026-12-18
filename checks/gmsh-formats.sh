#!/usr/bin/env bash
# Run with Gmsh 4.15 on PATH after building meshIn.
set -eu
meshIn=$(realpath "${1:-build/meshIn}")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
"$meshIn"

# Generate once so that differences in the meshing algorithm cannot affect cmp.
cat >> FarField0.geo <<'GEO'

Mesh.RecombinationAlgorithm = 0;
Mesh.Binary = 0;
Mesh 2;
Mesh.MshFileVersion = 2.2;
Save "legacy.msh";
Mesh.MshFileVersion = 4.1;
Save "modern.msh";
GEO
HOME="$work" gmsh FarField0.geo -0 -algo meshadapt -clscale 10
grep -q '^2\.2 0 ' legacy.msh
grep -q '^4\.1 0 ' modern.msh
"$meshIn" merge legacy.msh
mv inFoil.xml legacy.xml
"$meshIn" merge modern.msh
cmp legacy.xml inFoil.xml
