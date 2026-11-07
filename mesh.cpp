#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "CAD2D/MeshRegions.h"
#include "CAD2D/RectRegion.h"
#include "CAD2D/util.h"
#include "edgefunctions.h"
#include "params.h"

namespace {
using Point = std::array<double, 2>;

Point add(Point a, Point b) { return {{a[0] + b[0], a[1] + b[1]}}; }
Point subtract(Point a, Point b) { return {{a[0] - b[0], a[1] - b[1]}}; }
Point scale(Point a, double s) { return {{a[0] * s, a[1] * s}}; }
double cross(Point a, Point b) { return a[0] * b[1] - a[1] * b[0]; }

bool isWall(std::size_t edge) {
    return edge != 1 && edge != 7; // edge23: inlet; edge89: outlet.
}

std::vector<double> layerDistances(double first, double growth, double target, double maximum) {
    if (!std::isfinite(first) || !std::isfinite(growth) || !std::isfinite(target)
        || !std::isfinite(maximum) || first <= 0 || growth < 1 || target <= 0 || maximum < first) {
        throw std::runtime_error("Invalid layer parameters");
    }
    const int count = findNlayers(first, growth, target, maximum);
    std::vector<double> distances(1, 0.0);
    double height = first;
    for (int j = 0; j < count; ++j) {
        height = std::min(height, maximum);
        distances.push_back(distances.back() + height);
        height *= growth;
    }
    return distances;
}

// Insert the opening's exact normal stations into the adjacent wall's tangent
// distribution. The remaining wall length uses approximately tangential_size.
std::vector<double> wallStations(double length, bool opening_start, bool opening_end,
                                 const std::vector<double>& opening_distances) {
    if (!std::isfinite(tangential_size) || tangential_size <= 0) {
        throw std::runtime_error("Invalid tangential_size");
    }
    const double start = opening_start ? opening_distances.back() : 0.0;
    const double end = length - (opening_end ? opening_distances.back() : 0.0);
    if (end <= start) throw std::runtime_error("Opening layers exceed available wall length");
    std::vector<double> stations = opening_start ? opening_distances : std::vector<double>{0.0};
    const int middle_cells = std::max(1, static_cast<int>(std::ceil((end - start) / tangential_size)));
    for (int i = 1; i <= middle_cells; ++i) {
        stations.push_back(start + (end - start) * i / middle_cells);
    }
    if (opening_end) {
        for (int j = static_cast<int>(opening_distances.size()) - 2; j >= 0; --j) {
            stations.push_back(length - opening_distances[j]);
        }
    }
    return stations;
}

// Mapping provides the four discrete boundaries. Straight-line intersection
// preserves each prescribed normal layer, including the diagonal corner sides.
template <class Mapping>
RectRegion makeBlock(const std::string& name, int m, int n, Mapping point) {
    std::vector<std::vector<std::vector<double>>> edges(4);
    auto append = [&](int side, int i, int j) {
        const Point p = point(i, j);
        edges[side].push_back({p[0], p[1]});
    };
    for (int i = 0; i <= m; ++i) {
        append(0, i, 0);
        append(2, i, n);
    }
    for (int j = 0; j <= n; ++j) {
        append(1, m, j);
        append(3, 0, j);
    }
    RectRegion block(edges, name, true, tolerance);
    block.MeshGen(m, n, eStraightLine);
    return block;
}

// Check all four corner Jacobians of every bilinear quad, not only its area.
void checkBlock(const RectRegion& block) {
    const int stride = block.m_M + 1;
    for (int j = 0; j < block.m_N; ++j) {
        for (int i = 0; i < block.m_M; ++i) {
            const int a = j * stride + i;
            const int ids[4] = {a, a + 1, a + stride + 1, a + stride};
            for (int k = 0; k < 4; ++k) {
                const auto& p = block.m_pts[ids[k]];
                const auto& next = block.m_pts[ids[(k + 1) % 4]];
                const auto& prev = block.m_pts[ids[(k + 3) % 4]];
                const double jac = (next[0] - p[0]) * (prev[1] - p[1])
                                 - (next[1] - p[1]) * (prev[0] - p[0]);
                if (!std::isfinite(jac) || jac <= 0.0) {
                    throw std::runtime_error("Invalid quad in " + block.m_name);
                }
            }
        }
    }
}

void writeTecplot(const std::vector<RectRegion>& blocks,
                  const std::string& filename, const std::vector<double>& distances,
                  const std::vector<double>& opening_distances) {
    std::ofstream out(filename.c_str());
    if (!out) throw std::runtime_error("Cannot open " + filename);
    out << std::setprecision(17);
    out << "TITLE = \"L-shaped wall layers and inlet/outlet mesh (metres)\"\n"
        << "VARIABLES = \"X\", \"Y\"\n"
        << "DATASETAUXDATA FirstLayerHeight = \"" << first_height << "\"\n"
        << "DATASETAUXDATA GrowthRatio = \"" << growth_ratio << "\"\n"
        << "DATASETAUXDATA NormalLayers = \"" << distances.size() - 1 << "\"\n"
        << "DATASETAUXDATA ActualThickness = \"" << distances.back() << "\"\n"
        << "DATASETAUXDATA OpeningFirstLayerHeight = \"" << opening_first_height << "\"\n"
        << "DATASETAUXDATA OpeningGrowthRatio = \"" << opening_growth_ratio << "\"\n"
        << "DATASETAUXDATA OpeningTargetThickness = \"" << opening_target_thickness << "\"\n"
        << "DATASETAUXDATA OpeningLayers = \"" << opening_distances.size() - 1 << "\"\n"
        << "DATASETAUXDATA OpeningActualThickness = \"" << opening_distances.back() << "\"\n";
    for (const auto& block : blocks) {
        out << "ZONE T=\"" << block.m_name << "\", I=" << block.m_M + 1
            << ", J=" << block.m_N + 1 << ", DATAPACKING=POINT\n";
        for (const auto& p : block.m_pts) out << p[0] << ' ' << p[1] << '\n';
    }
    out.close();
    if (!out) throw std::runtime_error("Failed writing " + filename);
}

double loopArea(const MeshRegion& mesh, const std::vector<int>& loop) {
    double area = 0.0;
    for (std::size_t i = 0; i < loop.size(); ++i) {
        const auto& a = mesh.m_pts[loop[i]];
        const auto& b = mesh.m_pts[loop[(i + 1) % loop.size()]];
        area += a[0] * b[1] - a[1] * b[0];
    }
    return 0.5 * area;
}

std::vector<int> coreInterface(MeshRegions& layers) {
    const auto loops = layers.extractBoundaryPoints();
    if (loops.size() != 2) {
        throw std::runtime_error("Expected physical boundary and one core interface");
    }
    // The physical contour encloses both the layers and the empty core, and
    // therefore has larger absolute area than the core interface.
    std::vector<int> core_loop = std::abs(loopArea(layers, loops[0]))
                              < std::abs(loopArea(layers, loops[1])) ? loops[0] : loops[1];
    if (loopArea(layers, core_loop) < 0) std::reverse(core_loop.begin(), core_loop.end());
    return core_loop;
}

void writeCoreGeo(MeshRegions& layers) {
    const auto core_loop = coreInterface(layers);
    std::ofstream out("lshape_core.geo");
    if (!out) throw std::runtime_error("Cannot open lshape_core.geo");
    out << std::setprecision(17)
        << "// Exact interface nodes from the existing wall and opening mesh.\n"
        << "coreSize = " << core_size << ";\n"
        << "Mesh.MshFileVersion = 2.2;\nMesh.Binary = 0;\n"
        << "Mesh.ElementOrder = 1;\nMesh.Algorithm = 5;\n"
        << "Mesh.CharacteristicLengthMin = coreSize;\n"
        << "Mesh.CharacteristicLengthMax = coreSize;\n"
        << "Mesh.CharacteristicLengthExtendFromBoundary = 0;\n"
        << "Mesh.RecombinationAlgorithm = 1;\n"
        << "Mesh.Smoothing = 10;\n";
    const int count = static_cast<int>(core_loop.size());
    for (int i = 0; i < count; ++i) {
        const auto& p = layers.m_pts[core_loop[i]];
        out << "Point(" << i + 1 << ") = {" << p[0] << ", " << p[1]
            << ", 0, coreSize};\n";
    }
    for (int i = 0; i < count; ++i) {
        out << "Line(" << i + 1 << ") = {" << i + 1 << ", "
            << (i + 1) % count + 1 << "};\n";
    }
    out << "Transfinite Line {1:" << count << "} = 2;\nLine Loop(1) = {";
    for (int i = 0; i < count; ++i) out << (i ? ", " : "") << i + 1;
    out << "};\nPlane Surface(1) = {1};\nRecombine Surface {1};\n";
    out.close();
    if (!out) throw std::runtime_error("Failed writing lshape_core.geo");
    std::cout << "Core interface: " << count << " locked nodes/segments; target size: "
              << core_size << " m\n";
}

void checkCoreInterface(MeshRegions& layers, const MeshRegion& core,
                        const std::vector<int>& loop) {
    if (core.m_bndPts.size() != loop.size()) {
        throw std::runtime_error("Gmsh changed the core interface node count");
    }
    const std::set<int> expected(loop.begin(), loop.end());
    std::set<int> matched;
    std::map<int, int> mapping;
    for (int id : core.m_bndPts) {
        int layer_id = -1;
        if (!layers.pointIsExist(core.m_pts[id], layer_id)
            || expected.count(layer_id) == 0 || !matched.insert(layer_id).second) {
            throw std::runtime_error("Gmsh core interface node mismatch");
        }
        mapping[id] = layer_id;
    }
    std::set<std::set<int>> expected_edges;
    for (std::size_t i = 0; i < loop.size(); ++i) {
        expected_edges.insert({loop[i], loop[(i + 1) % loop.size()]});
    }
    std::vector<int> uses(core.m_edges.size(), 0);
    for (const auto& cell : core.m_cells) for (int edge : cell) ++uses[edge];
    for (std::size_t i = 0; i < uses.size(); ++i) {
        if (uses[i] == 1) {
            const auto& edge = core.m_edges[i];
            if (expected_edges.erase({mapping.at(edge[0]), mapping.at(edge[1])}) != 1) {
                throw std::runtime_error("Gmsh changed an interface segment");
            }
        }
    }
    if (!expected_edges.empty()) throw std::runtime_error("Missing core interface segments");
}

// MeshRegion cells store ordered edge IDs. Recover the ordered vertex IDs.
std::vector<int> cellVertices(const MeshRegion& mesh, const std::vector<int>& cell) {
    std::vector<int> result;
    for (std::size_t i = 0; i < cell.size(); ++i) {
        const auto& a = mesh.m_edges[cell[i]];
        const auto& b = mesh.m_edges[cell[(i + 1) % cell.size()]];
        result.push_back(a[0] == b[0] || a[0] == b[1] ? a[1] : a[0]);
    }
    return result;
}

// Save the actual first-stage topology for the second invocation. Seventeen
// digits preserve the interface coordinates on the ASCII MSH2 round trip.
void writeBoundaryMesh(const MeshRegion& mesh) {
    std::ofstream out("lshape_boundary_layer.msh");
    if (!out) throw std::runtime_error("Cannot open lshape_boundary_layer.msh");
    out << std::setprecision(17)
        << "$MeshFormat\n2.2 0 8\n$EndMeshFormat\n$Nodes\n" << mesh.m_pts.size() << '\n';
    for (std::size_t i = 0; i < mesh.m_pts.size(); ++i) {
        out << i + 1 << ' ' << mesh.m_pts[i][0] << ' ' << mesh.m_pts[i][1] << " 0\n";
    }
    out << "$EndNodes\n$Elements\n" << mesh.m_cells.size() << '\n';
    for (std::size_t i = 0; i < mesh.m_cells.size(); ++i) {
        const auto ids = cellVertices(mesh, mesh.m_cells[i]);
        if (ids.size() != 4) throw std::runtime_error("Expected quadrilateral wall/opening cells");
        out << i + 1 << " 3 2 1 1";
        for (int id : ids) out << ' ' << id + 1;
        out << '\n';
    }
    out << "$EndElements\n";
    out.close();
    if (!out) throw std::runtime_error("Failed writing lshape_boundary_layer.msh");
}

void checkCompleteMesh(MeshRegions& mesh) {
    double area = 0;
    for (const auto& cell : mesh.m_cells) {
        const auto ids = cellVertices(mesh, cell);
        if (ids.size() != 3 && ids.size() != 4) throw std::runtime_error("Invalid element type");
        const double cell_area = loopArea(mesh, ids);
        if (!std::isfinite(cell_area) || cell_area <= 0) throw std::runtime_error("Non-positive cell area");
        area += cell_area;
        for (std::size_t k = 0; k < ids.size(); ++k) {
            const auto& a = mesh.m_pts[ids[k]];
            const auto& b = mesh.m_pts[ids[(k + 1) % ids.size()]];
            const auto& c = mesh.m_pts[ids[(k + ids.size() - 1) % ids.size()]];
            const double jac = (b[0] - a[0]) * (c[1] - a[1])
                             - (b[1] - a[1]) * (c[0] - a[0]);
            if (!std::isfinite(jac) || jac <= 0) throw std::runtime_error("Invalid cell corner Jacobian");
        }
    }
    mesh.ResetBndPts();
    if (mesh.m_unSharedPts.size() != 1) throw std::runtime_error("Core interface did not close");
    double physical_area = 0;
    for (std::size_t i = 0; i < lshape::corners.size(); ++i) {
        physical_area += cross(lshape::corners[i], lshape::corners[(i + 1) % lshape::corners.size()]);
    }
    if (std::abs(area - 0.5 * physical_area) > 1.e-9) {
        throw std::runtime_error("Total cell area does not match the original fluid geometry");
    }
    std::cout << "Complete mesh area: " << area << " m^2; one physical boundary loop\n";
}

void writeCompleteTecplot(const MeshRegion& mesh, const std::string& filename) {
    std::ofstream out(filename.c_str());
    if (!out) throw std::runtime_error("Cannot open " + filename);
    out << std::setprecision(17)
        << "TITLE = \"L-shaped complete mesh (metres)\"\nVARIABLES = \"X\", \"Y\"\n"
        << "DATASETAUXDATA CoreTargetSize = \"" << core_size << "\"\n";
    for (int sides : {4, 3}) {
        std::vector<std::vector<int>> cells;
        for (const auto& cell : mesh.m_cells) {
            if (static_cast<int>(cell.size()) == sides) cells.push_back(cellVertices(mesh, cell));
        }
        if (cells.empty()) continue;
        out << "ZONE T=\"" << (sides == 4 ? "quadrilaterals" : "triangles")
            << "\", N=" << mesh.m_pts.size() << ", E=" << cells.size()
            << ", DATAPACKING=POINT, ZONETYPE="
            << (sides == 4 ? "FEQUADRILATERAL" : "FETRIANGLE") << '\n';
        for (const auto& p : mesh.m_pts) out << p[0] << ' ' << p[1] << '\n';
        for (const auto& cell : cells) {
            for (std::size_t k = 0; k < cell.size(); ++k) out << (k ? " " : "") << cell[k] + 1;
            out << '\n';
        }
    }
    out.close();
    if (!out) throw std::runtime_error("Failed writing " + filename);
}

// IDs are contiguous so outCOMPO preserves them as Nektar++ composites C[0..7].
// Geometry edges use the original lshape.geo point numbering.
const std::array<int, 12> boundary_ids = {{0, 1, 7, 7, 7, 7, 7, 2, 3, 4, 5, 6}};
const std::array<const char*, 8> boundary_names = {{
    "outer_bottom", "inlet", "outlet", "outer_arm_top",
    "outer_right", "outer_top", "outer_left", "insert"
}};

// defineBoundary evaluates this callback immediately. Its endpoints are the
// actual mesh nodes, including the nonuniform nodes near the square corners.
std::array<Point, 2> boundary_segment;
std::vector<double> boundarySegment(double s) {
    const Point p = add(scale(boundary_segment[0], 0.5 * (1.0 - s)),
                        scale(boundary_segment[1], 0.5 * (1.0 + s)));
    return {p[0], p[1]};
}

bool onGeometryEdge(Point p, std::size_t edge) {
    const Point a = lshape::corners[edge];
    const Point delta = subtract(lshape::corners[(edge + 1) % lshape::corners.size()], a);
    const double length = std::hypot(delta[0], delta[1]);
    const Point direction = scale(delta, 1.0 / length);
    const Point relative = subtract(p, a);
    const double position = relative[0] * direction[0] + relative[1] * direction[1];
    return std::abs(cross(direction, relative)) < tolerance
        && position >= -tolerance && position <= length + tolerance;
}

void definePhysicalBoundaries(MeshRegions& mesh) {
    std::vector<int> uses(mesh.m_edges.size(), 0);
    for (const auto& cell : mesh.m_cells) for (int edge : cell) ++uses[edge];
    std::array<int, 8> counts = {{}};
    std::array<double, 8> lengths = {{}};
    std::size_t assigned = 0;
    for (std::size_t edge = 0; edge < mesh.m_edges.size(); ++edge) {
        if (uses[edge] == 2) continue;
        if (uses[edge] != 1) throw std::runtime_error("Nonmanifold mesh edge");
        const auto& a = mesh.m_pts[mesh.m_edges[edge][0]];
        const auto& b = mesh.m_pts[mesh.m_edges[edge][1]];
        boundary_segment = {{{{a[0], a[1]}}, {{b[0], b[1]}}}};
        int geometry_edge = -1;
        for (std::size_t i = 0; i < lshape::corners.size(); ++i) {
            if (onGeometryEdge(boundary_segment[0], i) && onGeometryEdge(boundary_segment[1], i)) {
                if (geometry_edge != -1) throw std::runtime_error("Ambiguous physical boundary");
                geometry_edge = static_cast<int>(i);
            }
        }
        if (geometry_edge == -1) throw std::runtime_error("Unassigned physical boundary edge");
        const int id = boundary_ids[geometry_edge];
        mesh.defineBoundary(reinterpret_cast<void*>(boundarySegment), 1, id, 2);
        ++counts[id];
        lengths[id] += std::hypot(b[0] - a[0], b[1] - a[1]);
        ++assigned;
    }
    std::ofstream report("lshape_boundaries.csv");
    if (!report) throw std::runtime_error("Cannot open lshape_boundaries.csv");
    report << std::setprecision(17)
           << "boundary_id,composite,name,geometry_edges,mesh_edge_count,length_m\n";
    for (std::size_t id = 0; id < counts.size(); ++id) {
        if (counts[id] == 0) throw std::runtime_error("Empty physical boundary");
        report << id << ",C[" << id << "]," << boundary_names[id] << ",\"";
        bool first = true;
        for (std::size_t i = 0; i < boundary_ids.size(); ++i) {
            if (boundary_ids[i] == static_cast<int>(id)) {
                report << (first ? "" : ";") << i + 1 << '-' << (i + 1) % boundary_ids.size() + 1;
                first = false;
            }
        }
        report << "\"," << counts[id] << ',' << lengths[id] << '\n';
        std::cout << "Boundary C[" << id << "]: " << boundary_names[id]
                  << ", " << counts[id] << " edges, length " << lengths[id] << " m\n";
    }
    report.close();
    if (!report) throw std::runtime_error("Failed writing lshape_boundaries.csv");
    std::cout << "All " << assigned << " physical boundary edges assigned exactly once\n";
}
} // namespace

void generateBoundaryMesh() {
    const auto distances = layerDistances(first_height, growth_ratio, target_thickness, max_height);
    const auto opening_distances = layerDistances(opening_first_height, opening_growth_ratio,
                                                 opening_target_thickness, opening_target_thickness);
    const int opening_layers = static_cast<int>(opening_distances.size()) - 1;
    const int n = static_cast<int>(distances.size()) - 1;
    const double thickness = distances.back();
    const std::size_t count = lshape::corners.size();
    std::array<Point, 12> tangents, normals;
    std::array<double, 12> lengths;
    // +1: two-wall 90-degree corner; -1: two-wall 270-degree corner;
    //  0: a wall ends at an inlet/outlet plane.
    std::array<int, 12> corner_types = {{}};
    for (std::size_t i = 0; i < count; ++i) {
        const Point delta = subtract(lshape::corners[(i + 1) % count],
                                     lshape::corners[i]);
        lengths[i] = std::hypot(delta[0], delta[1]);
        tangents[i] = scale(delta, 1.0 / lengths[i]);
        normals[i] = {{-tangents[i][1], tangents[i][0]}};
    }
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t prev = (i + count - 1) % count;
        if (isWall(prev) && isWall(i)) {
            corner_types[i] = cross(tangents[prev], tangents[i]) > 0 ? 1 : -1;
        }
    }

    std::vector<RectRegion> blocks;
    std::array<int, 12> wall_blocks;
    wall_blocks.fill(-1);
    for (std::size_t edge = 0; edge < count; ++edge) {
        if (!isWall(edge)) continue;
        const std::size_t end = (edge + 1) % count;
        const std::size_t prev = (edge + count - 1) % count;
        // Reserve a thickness-by-thickness Cartesian patch at each 90-degree corner.
        const double trim0 = corner_types[edge] == 1 ? thickness : 0.0;
        const double trim1 = corner_types[end] == 1 ? thickness : 0.0;
        const double length = lengths[edge] - trim0 - trim1;
        if (length <= 0) throw std::runtime_error("Corner patches overlap on wall");
        const auto stations = wallStations(length, !isWall(prev), !isWall(end), opening_distances);
        const int m = static_cast<int>(stations.size()) - 1;
        const Point start = add(lshape::corners[edge], scale(tangents[edge], trim0));
        // At a 270-degree corner the interface is the 45-degree bisector.
        // Its distance from each wall is d, so the vector is n_prev+n_next
        // without normalisation. Each of the two adjacent quads has angle 135.
        const Point shift0 = corner_types[edge] == -1 ? normals[prev] : Point{{0, 0}};
        const Point shift1 = corner_types[end] == -1 ? normals[end] : Point{{0, 0}};
        auto point = [&](int i, int j) {
            Point p = add(start, scale(tangents[edge], stations[i]));
            p = add(p, scale(normals[edge], distances[j]));
            if (i == 0) p = add(p, scale(shift0, distances[j]));
            if (i == m) p = add(p, scale(shift1, distances[j]));
            return p;
        };
        const std::string name = "wall_" + std::to_string(edge + 1)
                               + "_" + std::to_string(end + 1);
        blocks.push_back(makeBlock(name, m, n, point));
        wall_blocks[edge] = static_cast<int>(blocks.size()) - 1;
        std::cout << name << ": " << m << " x " << n
                  << ", average wall spacing = " << length / m << " m\n";
    }
    for (std::size_t corner = 0; corner < count; ++corner) {
        if (corner_types[corner] != 1) continue;
        const std::size_t prev = (corner + count - 1) % count;
        auto point = [&](int i, int j) {
            return add(lshape::corners[corner],
                       add(scale(normals[prev], distances[i]),
                           scale(normals[corner], distances[j])));
        };
        blocks.push_back(makeBlock("corner90_" + std::to_string(corner + 1),
                                   n, n, point));
    }

    // Fill the clear opening between the two existing wall layers. Follow
    // their exact graded tangential stations on both sides. Both sides use the
    // independent opening_distances, so every opening-normal layer is uniform
    // across the aperture and the wall interfaces are conforming.
    for (std::size_t edge = 0; edge < count; ++edge) {
        if (isWall(edge)) continue;
        const auto& lower = blocks.at(wall_blocks[(edge + count - 1) % count]);
        const auto& upper = blocks.at(wall_blocks[(edge + 1) % count]);
        if (lower.m_M < opening_layers || upper.m_M < opening_layers) {
            throw std::runtime_error("Not enough adjacent wall columns at opening");
        }
        auto sidePoint = [](const RectRegion& wall, int column) {
            const auto& p = wall.m_pts[wall.m_N * (wall.m_M + 1) + column];
            return Point{{p[0], p[1]}};
        };
        const double clear_height = lengths[edge] - 2.0 * thickness;
        if (clear_height <= 0) throw std::runtime_error("Wall layers close opening");
        const int m = std::max(1, static_cast<int>(std::ceil(clear_height / tangential_size)));
        auto point = [&](int i, int j) {
            const Point a = sidePoint(lower, lower.m_M - j);
            const Point b = sidePoint(upper, j);
            const double t = static_cast<double>(i) / m;
            return add(scale(a, 1.0 - t), scale(b, t));
        };
        const std::string name = edge == 1 ? "inlet_2_3" : "outlet_8_9";
        // Construct before push_back: point reads the existing blocks.
        const auto opening = makeBlock(name, m, opening_layers, point);
        blocks.push_back(opening);
        std::cout << name << ": " << m << " x " << opening_layers
                  << " boundary-layer cells; clear-opening spacing = "
                  << clear_height / m << " m\n";
    }

    MeshRegions combined("lshape_boundary_layer", tolerance);
    for (const auto& block : blocks) {
        checkBlock(block);
        combined.AddRegion(block);
    }
    combined.ResetBndPts();
    combined.rebuildEdgesIndex();
    combined.m_name = "lshape_boundary_layer";
    combined.CheckMesh();
    writeTecplot(blocks, "lshape_boundary_layer.dat", distances, opening_distances);
    std::cout << std::setprecision(10)
              << "Normal layers: " << n << "; growth ratio: " << growth_ratio
              << "; layer heights (m):";
    for (int j = 1; j <= n; ++j) std::cout << ' ' << distances[j] - distances[j - 1];
    std::cout << "\nActual thickness: " << thickness << " m\n"
              << "Blocks: " << blocks.size() << "; merged nodes: " << combined.m_pts.size()
              << "; quadrilateral cells: " << combined.m_cells.size() << '\n';
    std::cout << "Opening layers: " << opening_layers << "; growth ratio: "
              << opening_growth_ratio << "; layer heights (m):";
    for (int j = 1; j <= opening_layers; ++j) {
        std::cout << ' ' << opening_distances[j] - opening_distances[j - 1];
    }
    std::cout << "\nOpening actual thickness: " << opening_distances.back() << " m\n";

    writeBoundaryMesh(combined);
    writeCoreGeo(combined);
    std::cout << "Boundary stage complete: lshape_boundary_layer.msh, "
                 "lshape_boundary_layer.dat, lshape_core.geo\n";
}

void mergeMeshes(const std::string& output) {
    MeshRegion boundary("boundary_layer", tolerance);
    if (boundary.loadFromMsh("lshape_boundary_layer.msh", std::acos(-1.0)) != 0
        || boundary.m_cells.empty()) {
        throw std::runtime_error("Cannot import lshape_boundary_layer.msh; run mesh-g --boundary first");
    }
    MeshRegions combined("lshape_boundary_layer", tolerance);
    combined.AddRegion(boundary);
    combined.ResetBndPts();
    combined.rebuildEdgesIndex();
    const auto core_loop = coreInterface(combined);
    MeshRegion core("core", tolerance);
    // Preserve Gmsh's recombined quads; checkCompleteMesh validates every
    // corner Jacobian instead of imposing the importer's default 135-degree cap.
    if (core.loadFromMsh("lshape_core.msh", std::acos(-1.0)) != 0 || core.m_cells.empty()) {
        throw std::runtime_error("Cannot import lshape_core.msh; run Gmsh before mesh-g --merge");
    }
    checkCoreInterface(combined, core, core_loop);
    std::size_t quads = 0, triangles = 0;
    for (const auto& cell : core.m_cells) {
        if (cell.size() == 4) ++quads;
        else if (cell.size() == 3) ++triangles;
    }
    std::cout << "Core: " << quads << " quads, " << triangles << " triangles\n";
    combined.AddRegion(core);
    combined.m_name = "lshape_complete";
    checkCompleteMesh(combined);
    combined.CheckMesh();
    writeCompleteTecplot(combined, output);
    definePhysicalBoundaries(combined);
    combined.outXml("lshape_mesh.xml");
    combined.outCOMPO("lshape_mesh.xml", {0});
    std::cout << "Complete mesh: " << combined.m_pts.size() << " nodes, "
              << combined.m_cells.size() << " cells\nOutput: " << output
              << "\nNektar++ mesh: lshape_mesh.xml\nBoundary IDs: lshape_boundaries.csv\n";
}

int main(int argc, char* argv[]) {
    try {
        if (argc == 2 && std::string(argv[1]) == "--boundary") {
            generateBoundaryMesh();
        } else if ((argc == 2 || argc == 3) && std::string(argv[1]) == "--merge") {
            mergeMeshes(argc == 3 ? argv[2] : "lshape_mesh.dat");
        } else {
            throw std::runtime_error("Usage: mesh-g --boundary | mesh-g --merge [output.dat]");
        }
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
