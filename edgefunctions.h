#ifndef EDGEFUNCTIONS_H
#define EDGEFUNCTIONS_H

#include <array>
#include <cstddef>
#include <vector>

namespace lshape {

// Source: /StorageLBM/LShape2D/lshape.geo. All coordinates below are in metres.
// Retain Gmsh points 1--12; points 13--30 only subdivide straight edges.
// Counter-clockwise fluid boundary: 1 -> 2 -> ... -> 12 -> 1.
// The L-shaped insert joins the right opening, so there is one boundary loop.
const std::array<std::array<double, 2>, 12> corners = {{
    {{0.004, 0.004}},  // 1: outer bottom left
    {{0.812, 0.004}},  // 2: inlet bottom
    {{0.812, 0.104}},  // 3: inlet top / insert bottom right
    {{0.204, 0.104}},  // 4: insert bottom left
    {{0.204, 2.208}},  // 5: insert tip left
    {{0.208, 2.208}},  // 6: insert tip right
    {{0.208, 0.108}},  // 7: insert inner corner
    {{0.812, 0.108}},  // 8: outlet bottom / insert top right
    {{0.812, 0.208}},  // 9: outlet top
    {{0.408, 0.208}},  // 10: outer re-entrant corner
    {{0.408, 2.308}},  // 11: outer top right
    {{0.004, 2.308}}   // 12: outer top left
}};

// CAD2D callback convention: s in [-1, 1], from the first corner to the second.
// Indices here are zero-based; callback names below use the original point IDs.
inline std::vector<double> straightEdge(std::size_t from, std::size_t to, double s) {
    const double t = 0.5 * (s + 1.0);
    return {(1.0 - t) * corners[from][0] + t * corners[to][0],
            (1.0 - t) * corners[from][1] + t * corners[to][1]};
}

inline std::vector<double> edge12(double s) {
    return straightEdge(0, 1, s);    // Outer bottom; Gmsh lines 1--3.
}
inline std::vector<double> edge23(double s) {
    return straightEdge(1, 2, s);    // Inlet; Gmsh line 4.
}
inline std::vector<double> edge34(double s) {
    return straightEdge(2, 3, s);    // Insert bottom; Gmsh lines 5--7.
}
inline std::vector<double> edge45(double s) {
    return straightEdge(3, 4, s);    // Insert left; Gmsh lines 8--10.
}
inline std::vector<double> edge56(double s) {
    return straightEdge(4, 5, s);    // Insert tip; Gmsh line 11.
}
inline std::vector<double> edge67(double s) {
    return straightEdge(5, 6, s);    // Insert right; Gmsh lines 12--14.
}
inline std::vector<double> edge78(double s) {
    return straightEdge(6, 7, s);    // Insert top; Gmsh lines 15--17.
}
inline std::vector<double> edge89(double s) {
    return straightEdge(7, 8, s);    // Outlet; Gmsh line 18.
}
inline std::vector<double> edge910(double s) {
    return straightEdge(8, 9, s);    // Outer arm top; Gmsh lines 19--21.
}
inline std::vector<double> edge1011(double s) {
    return straightEdge(9, 10, s);   // Outer right; Gmsh lines 22--24.
}
inline std::vector<double> edge1112(double s) {
    return straightEdge(10, 11, s);  // Outer top; Gmsh lines 25--27.
}
inline std::vector<double> edge121(double s) {
    return straightEdge(11, 0, s);   // Outer left; Gmsh lines 28--30.
}

using EdgeFunction = std::vector<double> (*)(double);
const std::array<EdgeFunction, 12> boundary_edges = {{
    edge12, edge23, edge34, edge45, edge56, edge67,
    edge78, edge89, edge910, edge1011, edge1112, edge121
}};

} // namespace lshape

#endif
