#include "UniformOptimizer.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

#include <gurobi_c++.h>
#include <nlohmann/json.hpp>

namespace Metro {

using json = nlohmann::json;

// ─────────────────────────── helpers ───────────────────────────

UniformOptimizer::Dir8 UniformOptimizer::snapToOctilinear(double dx, double dy) {
    double angle = std::atan2(dy, dx);
    constexpr double pi = 3.14159265358979323846;
    // Round to nearest 45°
    int sector = static_cast<int>(std::round(angle / (pi / 4)));
    double snapped = sector * (pi / 4);
    double c = std::cos(snapped);
    double s = std::sin(snapped);
    // Clean up near-zero values
    if (std::fabs(c) < 1e-9) c = 0.0;
    if (std::fabs(s) < 1e-9) s = 0.0;
    double len = std::sqrt(c * c + s * s);
    return {c / len, s / len};
}

double UniformOptimizer::edgeLengthAlongDir(double dx, double dy, const Dir8& dir) {
    if (std::fabs(dir.dx) > 1e-9) return dx / dir.dx;
    if (std::fabs(dir.dy) > 1e-9) return dy / dir.dy;
    return 0.0;
}

// ─────────────────────────── loading ───────────────────────────

UniformOptimizer::UniformOptimizer(const std::string& octilinearJsonPath)
    : inputPath(octilinearJsonPath) {
    loadJson();
    computeDegrees();
    buildAdjacency();
    findChains();
}

void UniformOptimizer::loadJson() {
    std::ifstream ifs(inputPath);
    if (!ifs.is_open())
        throw std::runtime_error("Cannot open input file: " + inputPath);

    // Keep raw text for pass-through fields
    std::ostringstream ss;
    ss << ifs.rdbuf();
    rawJsonText = ss.str();
    ifs.close();

    json j = json::parse(rawJsonText);

    nodes.clear();
    idToIndex.clear();
    edges.clear();

    if (!j.contains("nodes") || !j["nodes"].is_array())
        throw std::runtime_error("Input JSON missing 'nodes' array");

    for (const auto& n : j["nodes"]) {
        Node nd;
        nd.id = n["id"].get<std::string>();
        nd.name = n.value("label", std::string(""));
        nd.x0 = n["metadata"]["x"].get<double>();
        nd.y0 = n["metadata"]["y"].get<double>();
        nd.x = nd.x0;
        nd.y = nd.y0;
        idToIndex[nd.id] = nodes.size();
        nodes.push_back(nd);
    }

    if (j.contains("edges") && j["edges"].is_array()) {
        for (const auto& e : j["edges"]) {
            Edge ed;
            ed.sourceId = e["source"].get<std::string>();
            ed.targetId = e["target"].get<std::string>();
            ed.weight = (e.contains("metadata") && e["metadata"].contains("time"))
                ? e["metadata"]["time"].get<double>() : 1.0;
            if (e.contains("metadata") && e["metadata"].contains("lines")) {
                for (const auto& ln : e["metadata"]["lines"])
                    ed.lines.push_back(ln.get<std::string>());
            }
            edges.push_back(ed);
        }
    }

    std::cout << "[UniformOptimizer] Loaded " << nodes.size() << " nodes, "
              << edges.size() << " edges" << std::endl;
}

void UniformOptimizer::computeDegrees() {
    // Degree = number of unique neighbors across all edges
    std::unordered_map<std::string, std::unordered_set<std::string>> neighbors;
    for (const auto& e : edges) {
        neighbors[e.sourceId].insert(e.targetId);
        neighbors[e.targetId].insert(e.sourceId);
    }
    int deg2 = 0, junction = 0;
    for (auto& nd : nodes) {
        auto it = neighbors.find(nd.id);
        nd.degree = it != neighbors.end() ? static_cast<int>(it->second.size()) : 0;
        if (nd.degree == 2) ++deg2; else ++junction;
    }
    std::cout << "[UniformOptimizer] Degree-2: " << deg2
              << ", Junction/Terminal: " << junction << std::endl;
}

void UniformOptimizer::buildAdjacency() {
    adjacency.clear();
    for (const auto& e : edges) {
        adjacency[e.sourceId].insert(e.targetId);
        adjacency[e.targetId].insert(e.sourceId);
    }
}

void UniformOptimizer::findChains() {
    chains.clear();
    std::unordered_set<std::string> visited;

    for (size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].degree == 2) continue; // start only from junctions/terminals
        if (nodes[i].degree == 0) continue;

        auto it = adjacency.find(nodes[i].id);
        if (it == adjacency.end()) continue;

        for (const std::string& neighborId : it->second) {
            auto ni = idToIndex.find(neighborId);
            if (ni == idToIndex.end()) continue;
            if (nodes[ni->second].degree != 2) continue;

            // Check if this chain direction was already traversed
            std::string edgeKey = std::min(nodes[i].id, neighborId) + "-" +
                                  std::max(nodes[i].id, neighborId);
            if (visited.count(edgeKey)) continue;

            // Walk along degree-2 nodes
            Chain chain;
            chain.nodeIndices.push_back(static_cast<int>(i));

            std::string prev = nodes[i].id;
            std::string cur = neighborId;

            while (true) {
                auto ci = idToIndex.find(cur);
                if (ci == idToIndex.end()) break;
                int curIdx = static_cast<int>(ci->second);
                chain.nodeIndices.push_back(curIdx);

                // Mark edge as visited
                std::string ek = std::min(prev, cur) + "-" + std::max(prev, cur);
                visited.insert(ek);

                if (nodes[curIdx].degree != 2) break; // reached another junction

                // Find next neighbor (not prev)
                auto adjIt = adjacency.find(cur);
                if (adjIt == adjacency.end()) break;
                std::string next;
                bool found = false;
                for (const auto& nb : adjIt->second) {
                    if (nb != prev) { next = nb; found = true; break; }
                }
                if (!found) break;
                prev = cur;
                cur = next;
            }

            if (chain.nodeIndices.size() >= 3) {
                // At least: junction + 1 degree-2 + junction
                chains.push_back(chain);
            }
        }
    }

    int totalDeg2 = 0;
    for (const auto& c : chains) totalDeg2 += static_cast<int>(c.nodeIndices.size()) - 2;

    // Build node-to-chain mapping
    nodeChainIndex.assign(nodes.size(), -1);
    for (size_t ci = 0; ci < chains.size(); ++ci) {
        for (int idx : chains[ci].nodeIndices)
            nodeChainIndex[idx] = static_cast<int>(ci);
    }

    // Compute average edge length
    double totalEdgeLen = 0.0;
    for (const auto& e : edges) {
        auto si = idToIndex.find(e.sourceId);
        auto ti = idToIndex.find(e.targetId);
        if (si == idToIndex.end() || ti == idToIndex.end()) continue;
        double dx = nodes[ti->second].x0 - nodes[si->second].x0;
        double dy = nodes[ti->second].y0 - nodes[si->second].y0;
        totalEdgeLen += std::sqrt(dx * dx + dy * dy);
    }
    avgEdgeLen = edges.empty() ? 1.0 : totalEdgeLen / edges.size();

    std::cout << "[UniformOptimizer] Found " << chains.size() << " chains with "
              << totalDeg2 << " movable degree-2 nodes"
              << ", avgEdgeLen=" << avgEdgeLen << std::endl;
}

// ────────────────────── polyline helpers (crossing mode) ──────────────────────

UniformOptimizer::Polyline UniformOptimizer::buildPolyline(const Chain& chain) const {
    Polyline pl;
    int n = static_cast<int>(chain.nodeIndices.size());

    // Pass 1: identify bend points by snapped direction changes
    pl.bendPoints.emplace_back(nodes[chain.nodeIndices[0]].x0,
                               nodes[chain.nodeIndices[0]].y0);

    Dir8 prevSnapped = {0, 0};
    for (int i = 0; i + 1 < n; ++i) {
        const Node& a = nodes[chain.nodeIndices[i]];
        const Node& b = nodes[chain.nodeIndices[i + 1]];
        Dir8 snapped = snapToOctilinear(b.x0 - a.x0, b.y0 - a.y0);

        bool sameDir = (i > 0) &&
                       std::fabs(snapped.dx - prevSnapped.dx) < 1e-9 &&
                       std::fabs(snapped.dy - prevSnapped.dy) < 1e-9;

        if (i > 0 && !sameDir) {
            pl.bendPoints.emplace_back(a.x0, a.y0);
        }
        prevSnapped = snapped;
    }

    pl.bendPoints.emplace_back(nodes[chain.nodeIndices.back()].x0,
                               nodes[chain.nodeIndices.back()].y0);

    // Pass 2: compute segments from consecutive bend points
    double arc = 0.0;
    for (size_t k = 0; k + 1 < pl.bendPoints.size(); ++k) {
        double dx = pl.bendPoints[k + 1].first  - pl.bendPoints[k].first;
        double dy = pl.bendPoints[k + 1].second - pl.bendPoints[k].second;
        double len = std::sqrt(dx * dx + dy * dy);

        Segment seg;
        seg.arcStart = arc;
        seg.length = len;
        if (len > 1e-12) {
            seg.dx = dx / len;
            seg.dy = dy / len;
        } else {
            seg.dx = 1.0;
            seg.dy = 0.0;
        }
        pl.segments.push_back(seg);
        arc += len;
    }
    pl.totalLength = arc;
    return pl;
}

std::pair<double, double> UniformOptimizer::evalPolyline(const Polyline& pl, double t) const {
    if (t <= 0.0) return pl.bendPoints.front();
    if (t >= pl.totalLength) return pl.bendPoints.back();

    for (size_t k = 0; k < pl.segments.size(); ++k) {
        const auto& seg = pl.segments[k];
        if (t <= seg.arcStart + seg.length + 1e-12) {
            double dt = t - seg.arcStart;
            double bx = pl.bendPoints[k].first;
            double by = pl.bendPoints[k].second;
            return {bx + dt * seg.dx, by + dt * seg.dy};
        }
    }
    return pl.bendPoints.back();
}

// ────────────────────── solve: non-crossing mode ──────────────────────

void UniformOptimizer::solveNonCrossing(const Config& cfg) {
    std::cout << "[UniformOptimizer] Non-crossing mode" << std::endl;

    GRBEnv env(true);
    env.set(GRB_IntParam_OutputFlag, 1);
    env.start();

    GRBModel model(env);
    model.set(GRB_StringAttr_ModelName, "uniform_spacing_noncross");
    model.set(GRB_DoubleParam_TimeLimit, cfg.timeLimitSec);
    model.set(GRB_DoubleParam_MIPGap, cfg.mipGap);

    if (cfg.logToFile) {
        try {
            auto logPath = std::filesystem::path(inputPath).parent_path() / "uniform.log";
            std::ofstream(logPath.string(), std::ios::trunc).close();
            model.set(GRB_StringParam_LogFile, logPath.string());
        } catch (...) {}
    }

    std::unordered_map<int, GRBVar> xVar, yVar;

    double globalMinX = 1e18, globalMaxX = -1e18;
    double globalMinY = 1e18, globalMaxY = -1e18;
    for (const auto& nd : nodes) {
        globalMinX = std::min(globalMinX, nd.x0);
        globalMaxX = std::max(globalMaxX, nd.x0);
        globalMinY = std::min(globalMinY, nd.y0);
        globalMaxY = std::max(globalMaxY, nd.y0);
    }
    double pad = (globalMaxX - globalMinX) * 0.5;

    for (const auto& chain : chains) {
        for (size_t i = 1; i + 1 < chain.nodeIndices.size(); ++i) {
            int idx = chain.nodeIndices[i];
            if (xVar.count(idx)) continue;
            xVar[idx] = model.addVar(globalMinX - pad, globalMaxX + pad, 0.0,
                                     GRB_CONTINUOUS, "x_" + std::to_string(idx));
            yVar[idx] = model.addVar(globalMinY - pad, globalMaxY + pad, 0.0,
                                     GRB_CONTINUOUS, "y_" + std::to_string(idx));
        }
    }
    model.update();

    GRBQuadExpr obj = 0;
    int totalDirectionConstraints = 0;
    int totalEdges = 0;

    for (const auto& chain : chains) {
        int n = static_cast<int>(chain.nodeIndices.size());
        int numEdges = n - 1;

        struct EdgeInfo {
            double udx, udy; // actual unit direction from initial positions
            double origLen;
        };
        std::vector<EdgeInfo> edgeInfos(numEdges);

        double totalLen = 0.0;
        for (int e = 0; e < numEdges; ++e) {
            const Node& a = nodes[chain.nodeIndices[e]];
            const Node& b = nodes[chain.nodeIndices[e + 1]];
            double dx = b.x0 - a.x0;
            double dy = b.y0 - a.y0;
            double len = std::sqrt(dx * dx + dy * dy);
            edgeInfos[e].origLen = len;
            if (len > 1e-12) {
                edgeInfos[e].udx = dx / len;
                edgeInfos[e].udy = dy / len;
            } else {
                edgeInfos[e].udx = 1.0;
                edgeInfos[e].udy = 0.0;
            }
            totalLen += len;
        }
        double idealLen = totalLen / numEdges;

        auto getX = [&](int pos) -> GRBLinExpr {
            int idx = chain.nodeIndices[pos];
            if (nodes[idx].degree != 2) return GRBLinExpr(nodes[idx].x0);
            return GRBLinExpr(xVar.at(idx));
        };
        auto getY = [&](int pos) -> GRBLinExpr {
            int idx = chain.nodeIndices[pos];
            if (nodes[idx].degree != 2) return GRBLinExpr(nodes[idx].y0);
            return GRBLinExpr(yVar.at(idx));
        };

        for (int e = 0; e < numEdges; ++e) {
            GRBLinExpr dx_expr = getX(e + 1) - getX(e);
            GRBLinExpr dy_expr = getY(e + 1) - getY(e);
            double udx = edgeInfos[e].udx;
            double udy = edgeInfos[e].udy;
            std::string sfx = std::to_string(chain.nodeIndices[e]) + "_" +
                              std::to_string(chain.nodeIndices[e + 1]);

            // Direction constraint: edge must stay parallel to original direction
            // cross product == 0:  dx * udy - dy * udx == 0
            model.addConstr(dx_expr * udy - dy_expr * udx == 0, "dir_" + sfx);
            totalDirectionConstraints++;

            // Compute edge length as a linear expression
            // lambda = dx / udx (use the component with larger magnitude for stability)
            GRBLinExpr lambda_expr;
            if (std::fabs(udx) >= std::fabs(udy))
                lambda_expr = dx_expr * (1.0 / udx);
            else
                lambda_expr = dy_expr * (1.0 / udy);

            // Adaptive minimum: cap at original length to guarantee feasibility
            double minLen = std::min(idealLen * cfg.minEdgeLengthFactor,
                                     edgeInfos[e].origLen * 0.9);
            if (minLen < 1e-6) minLen = 1e-6;
            model.addConstr(lambda_expr >= minLen, "pos_" + sfx);

            // Uniformity objective
            obj += cfg.uniformityWeight * (lambda_expr - idealLen) * (lambda_expr - idealLen);
            totalEdges++;
        }

        // Displacement for degree-2 nodes
        for (int i = 1; i + 1 < n; ++i) {
            int idx = chain.nodeIndices[i];
            obj += cfg.displacementWeight *
                ((xVar.at(idx) - nodes[idx].x0) * (xVar.at(idx) - nodes[idx].x0) +
                 (yVar.at(idx) - nodes[idx].y0) * (yVar.at(idx) - nodes[idx].y0));
        }
    }

    // ── Spacing constraints: keep non-adjacent nodes apart ──
    int spacingConstraints = 0;
    if (cfg.enableSpacing) {
        double minSpacing = cfg.minSpacingFactor * avgEdgeLen;
        double searchRadius = cfg.spacingRadiusFactor * avgEdgeLen;

        // Build set of edge-adjacent pairs for quick lookup
        std::set<std::pair<int, int>> edgeAdj;
        for (const auto& e : edges) {
            auto si = idToIndex.find(e.sourceId);
            auto ti = idToIndex.find(e.targetId);
            if (si == idToIndex.end() || ti == idToIndex.end()) continue;
            int a = static_cast<int>(si->second);
            int b = static_cast<int>(ti->second);
            edgeAdj.insert({std::min(a, b), std::max(a, b)});
        }

        int N = static_cast<int>(nodes.size());
        for (int i = 0; i < N; ++i) {
            for (int j = i + 1; j < N; ++j) {
                // Skip if both are junctions (fixed, can't help)
                if (nodes[i].degree != 2 && nodes[j].degree != 2) continue;
                // Skip if edge-adjacent (already constrained by chain)
                if (edgeAdj.count({i, j})) continue;

                double dx0 = nodes[j].x0 - nodes[i].x0;
                double dy0 = nodes[j].y0 - nodes[i].y0;
                double dist0 = std::sqrt(dx0 * dx0 + dy0 * dy0);
                if (dist0 > searchRadius) continue;

                // Determine dominant separation axis from initial positions
                auto getVarX = [&](int idx) -> GRBLinExpr {
                    if (nodes[idx].degree == 2 && xVar.count(idx))
                        return GRBLinExpr(xVar.at(idx));
                    return GRBLinExpr(nodes[idx].x0);
                };
                auto getVarY = [&](int idx) -> GRBLinExpr {
                    if (nodes[idx].degree == 2 && yVar.count(idx))
                        return GRBLinExpr(yVar.at(idx));
                    return GRBLinExpr(nodes[idx].y0);
                };

                std::string sfx = std::to_string(i) + "_" + std::to_string(j);

                if (std::fabs(dx0) >= std::fabs(dy0)) {
                    // Enforce x-separation
                    if (dx0 >= 0)
                        model.addConstr(getVarX(j) - getVarX(i) >= minSpacing,
                                        "spx_" + sfx);
                    else
                        model.addConstr(getVarX(i) - getVarX(j) >= minSpacing,
                                        "spx_" + sfx);
                } else {
                    // Enforce y-separation
                    if (dy0 >= 0)
                        model.addConstr(getVarY(j) - getVarY(i) >= minSpacing,
                                        "spy_" + sfx);
                    else
                        model.addConstr(getVarY(i) - getVarY(j) >= minSpacing,
                                        "spy_" + sfx);
                }
                spacingConstraints++;
            }
        }
        std::cout << "[UniformOptimizer] Spacing constraints: " << spacingConstraints
                  << " (minSpacing=" << minSpacing << ")" << std::endl;
    }

    model.setObjective(obj, GRB_MINIMIZE);
    model.update();

    std::cout << "[UniformOptimizer] Direction constraints: " << totalDirectionConstraints
              << ", Uniformity edges: " << totalEdges << std::endl;
    std::cout << "[UniformOptimizer] Variables: " << model.get(GRB_IntAttr_NumVars)
              << ", Constraints: " << model.get(GRB_IntAttr_NumConstrs) << std::endl;
    std::cout << "[UniformOptimizer] Optimizing..." << std::endl;

    model.optimize();

    int status = model.get(GRB_IntAttr_Status);
    int solCount = model.get(GRB_IntAttr_SolCount);
    std::cout << "[UniformOptimizer] Status: " << status << ", Solutions: " << solCount << std::endl;

    if (solCount == 0)
        throw std::runtime_error("No feasible solution found, status=" + std::to_string(status));

    for (auto& [idx, var] : xVar)
        nodes[idx].x = var.get(GRB_DoubleAttr_X);
    for (auto& [idx, var] : yVar)
        nodes[idx].y = var.get(GRB_DoubleAttr_X);

    double maxDisp = 0.0;
    int moved = 0;
    for (auto& [idx, var] : xVar) {
        double dx = nodes[idx].x - nodes[idx].x0;
        double dy = nodes[idx].y - nodes[idx].y0;
        double d = std::sqrt(dx * dx + dy * dy);
        if (d > 1e-9) ++moved;
        maxDisp = std::max(maxDisp, d);
    }
    std::cout << "[UniformOptimizer] Moved " << moved << " nodes, max displacement: "
              << maxDisp << std::endl;
}

// ────────────────────── solve: crossing mode ──────────────────────

void UniformOptimizer::solveCrossing(const Config& cfg) {
    std::cout << "[UniformOptimizer] Crossing mode (arc-length parameterization)" << std::endl;

    GRBEnv env(true);
    env.set(GRB_IntParam_OutputFlag, 1);
    env.start();

    GRBModel model(env);
    model.set(GRB_StringAttr_ModelName, "uniform_spacing_crossing");
    model.set(GRB_DoubleParam_TimeLimit, cfg.timeLimitSec);
    model.set(GRB_DoubleParam_MIPGap, cfg.mipGap);

    if (cfg.logToFile) {
        try {
            auto logPath = std::filesystem::path(inputPath).parent_path() / "uniform.log";
            std::ofstream(logPath.string(), std::ios::trunc).close();
            model.set(GRB_StringParam_LogFile, logPath.string());
        } catch (...) {}
    }

    // For each chain, create arc-length variables for degree-2 nodes
    struct ChainVars {
        int chainIdx;
        Polyline polyline;
        std::vector<int> deg2Indices;  // node indices of movable nodes
        std::vector<double> origArc;   // original arc-length positions
        std::vector<GRBVar> tVar;      // arc-length variables
    };
    std::vector<ChainVars> allChainVars;

    for (size_t ci = 0; ci < chains.size(); ++ci) {
        const auto& chain = chains[ci];
        ChainVars cv;
        cv.chainIdx = static_cast<int>(ci);
        cv.polyline = buildPolyline(chain);
        double L = cv.polyline.totalLength;

        int n = static_cast<int>(chain.nodeIndices.size());
        int numDeg2 = n - 2;

        // Compute original arc-length positions for each node in the chain
        std::vector<double> origArcs(n, 0.0);
        for (int i = 1; i < n; ++i) {
            const Node& a = nodes[chain.nodeIndices[i - 1]];
            const Node& b = nodes[chain.nodeIndices[i]];
            double dx = b.x0 - a.x0;
            double dy = b.y0 - a.y0;
            origArcs[i] = origArcs[i - 1] + std::sqrt(dx * dx + dy * dy);
        }

        double idealGap = L / (n - 1);

        for (int i = 1; i + 1 < n; ++i) {
            cv.deg2Indices.push_back(chain.nodeIndices[i]);
            cv.origArc.push_back(origArcs[i]);
            // Adaptive bounds: at least a small margin from endpoints
            double lb = idealGap * cfg.minEdgeLengthFactor * 0.5;
            double ub = L - lb;
            if (lb > origArcs[i] * 0.5) lb = origArcs[i] * 0.5;
            if (lb < 1e-6) lb = 1e-6;
            cv.tVar.push_back(model.addVar(
                lb, ub, 0.0, GRB_CONTINUOUS,
                "t_" + std::to_string(chain.nodeIndices[i])));
        }

        allChainVars.push_back(std::move(cv));
    }

    model.update();

    GRBQuadExpr obj = 0;

    for (size_t ci = 0; ci < allChainVars.size(); ++ci) {
        auto& cv = allChainVars[ci];
        const auto& chain = chains[cv.chainIdx];
        int n = static_cast<int>(chain.nodeIndices.size());
        double L = cv.polyline.totalLength;
        double idealGap = L / (n - 1);
        int numDeg2 = static_cast<int>(cv.tVar.size());

        // Ordering constraints with adaptive minimum gap
        if (numDeg2 > 0) {
            std::string pfx = "c" + std::to_string(ci) + "_";
            for (int i = 0; i < numDeg2; ++i) {
                double prevArc = (i == 0) ? 0.0 : cv.origArc[i - 1];
                double curArc = cv.origArc[i];
                double origGap = curArc - prevArc;
                double minGap = std::min(idealGap * cfg.minEdgeLengthFactor,
                                         origGap * 0.9);
                if (minGap < 1e-6) minGap = 1e-6;

                if (i == 0)
                    model.addConstr(cv.tVar[0] >= minGap, pfx + "ord_first");
                else
                    model.addConstr(cv.tVar[i] - cv.tVar[i - 1] >= minGap,
                                    pfx + "ord_" + std::to_string(i));
            }
            double lastOrigGap = L - cv.origArc.back();
            double lastMinGap = std::min(idealGap * cfg.minEdgeLengthFactor,
                                         lastOrigGap * 0.9);
            if (lastMinGap < 1e-6) lastMinGap = 1e-6;
            model.addConstr(cv.tVar.back() <= L - lastMinGap, pfx + "ord_last");
        }

        // Uniformity objective: all gaps should equal idealGap
        // gap_0 = t[0] - 0, gap_i = t[i] - t[i-1], gap_last = L - t[last]
        {
            // First gap: t[0] - 0
            obj += cfg.uniformityWeight * (cv.tVar[0] - idealGap) * (cv.tVar[0] - idealGap);
            // Middle gaps
            for (int i = 0; i + 1 < numDeg2; ++i) {
                GRBLinExpr gap = cv.tVar[i + 1] - cv.tVar[i];
                obj += cfg.uniformityWeight * (gap - idealGap) * (gap - idealGap);
            }
            // Last gap: L - t[last]
            GRBLinExpr lastGap = -cv.tVar.back() + L;
            obj += cfg.uniformityWeight * (lastGap - idealGap) * (lastGap - idealGap);
        }

        // Displacement objective: (t[i] - origArc[i])^2
        for (int i = 0; i < numDeg2; ++i) {
            obj += cfg.displacementWeight *
                (cv.tVar[i] - cv.origArc[i]) * (cv.tVar[i] - cv.origArc[i]);
        }
    }

    model.setObjective(obj, GRB_MINIMIZE);

    std::cout << "[UniformOptimizer] Variables: " << model.get(GRB_IntAttr_NumVars)
              << ", Constraints: " << model.get(GRB_IntAttr_NumConstrs) << std::endl;
    std::cout << "[UniformOptimizer] Optimizing..." << std::endl;

    model.optimize();

    int status = model.get(GRB_IntAttr_Status);
    int solCount = model.get(GRB_IntAttr_SolCount);
    std::cout << "[UniformOptimizer] Status: " << status << ", Solutions: " << solCount << std::endl;

    if (solCount == 0)
        throw std::runtime_error("No feasible solution found, status=" + std::to_string(status));

    // Extract results: convert arc-length to 2D positions and store for writeJson
    wasCrossingMode = true;
    chainPolylines.resize(chains.size());
    chainNodeT.resize(chains.size());

    int snappedCount = 0;
    for (auto& cv : allChainVars) {
        int ci = cv.chainIdx;
        chainPolylines[ci] = cv.polyline;
        chainNodeT[ci].clear();

        const auto& chain = chains[ci];
        int n = static_cast<int>(chain.nodeIndices.size());
        double L = cv.polyline.totalLength;
        double idealGap = L / (n - 1);
        double snapThreshold = idealGap * cfg.bendSnapFraction;

        chainNodeT[ci][chain.nodeIndices.front()] = 0.0;
        chainNodeT[ci][chain.nodeIndices.back()] = L;

        // Compute bend point arc-lengths (interior only, excluding endpoints)
        std::vector<double> bendArcs;
        for (size_t k = 1; k < cv.polyline.segments.size(); ++k)
            bendArcs.push_back(cv.polyline.segments[k].arcStart);

        for (size_t i = 0; i < cv.tVar.size(); ++i) {
            double t = cv.tVar[i].get(GRB_DoubleAttr_X);

            // Snap to nearest bend point if within threshold
            for (double ba : bendArcs) {
                if (std::fabs(t - ba) < snapThreshold) {
                    t = ba;
                    snappedCount++;
                    break;
                }
            }

            auto [px, py] = evalPolyline(cv.polyline, t);
            int idx = cv.deg2Indices[i];
            nodes[idx].x = px;
            nodes[idx].y = py;
            chainNodeT[ci][idx] = t;
        }
    }
    if (snappedCount > 0)
        std::cout << "[UniformOptimizer] Snapped " << snappedCount
                  << " nodes to nearby bend points" << std::endl;

    double maxDisp = 0.0;
    int moved = 0;
    for (auto& cv : allChainVars) {
        for (int idx : cv.deg2Indices) {
            double dx = nodes[idx].x - nodes[idx].x0;
            double dy = nodes[idx].y - nodes[idx].y0;
            double d = std::sqrt(dx * dx + dy * dy);
            if (d > 1e-9) ++moved;
            maxDisp = std::max(maxDisp, d);
        }
    }
    std::cout << "[UniformOptimizer] Moved " << moved << " nodes, max displacement: "
              << maxDisp << std::endl;
}

// ────────────────────── public solve entry ──────────────────────

void UniformOptimizer::solve(const Config& cfg) {
    std::cout << "\n========================================" << std::endl;
    std::cout << " Uniform Spacing Optimizer" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "  Uniformity weight (alpha): " << cfg.uniformityWeight << std::endl;
    std::cout << "  Displacement weight (beta): " << cfg.displacementWeight << std::endl;
    std::cout << "  Min edge length factor: " << cfg.minEdgeLengthFactor << std::endl;
    std::cout << "  Allow cross-bend: " << (cfg.allowCrossBend ? "YES" : "NO") << std::endl;
    std::cout << "  Enable spacing:   " << (cfg.enableSpacing ? "YES" : "NO") << std::endl;
    if (cfg.enableSpacing)
        std::cout << "  Min spacing factor: " << cfg.minSpacingFactor
                  << ", Radius factor: " << cfg.spacingRadiusFactor << std::endl;
    std::cout << "========================================\n" << std::endl;

    if (cfg.allowCrossBend)
        solveCrossing(cfg);
    else
        solveNonCrossing(cfg);
}

// ────────────────────── output ──────────────────────

void UniformOptimizer::writeJson(const std::string& outPath) const {
    // Parse original JSON to preserve all fields
    json j = json::parse(rawJsonText);

    // Update node coordinates
    for (auto& nj : j["nodes"]) {
        std::string id = nj["id"].get<std::string>();
        auto it = idToIndex.find(id);
        if (it == idToIndex.end()) continue;
        const Node& nd = nodes[it->second];
        nj["metadata"]["x"] = nd.x;
        nj["metadata"]["y"] = nd.y;
    }

    // For crossing mode, build edge-to-chain map so we can insert bend points
    // Key: (min(nodeIdx), max(nodeIdx)) -> chain index
    std::map<std::pair<int,int>, int> edgeToChain;
    if (wasCrossingMode) {
        for (size_t ci = 0; ci < chains.size(); ++ci) {
            const auto& ch = chains[ci];
            for (size_t k = 0; k + 1 < ch.nodeIndices.size(); ++k) {
                int a = ch.nodeIndices[k], b = ch.nodeIndices[k + 1];
                edgeToChain[{std::min(a, b), std::max(a, b)}] = static_cast<int>(ci);
            }
        }
    }

    auto getBendArcs = [](const Polyline& pl) -> std::vector<double> {
        std::vector<double> arcs;
        arcs.push_back(0.0);
        for (size_t k = 1; k < pl.segments.size(); ++k)
            arcs.push_back(pl.segments[k].arcStart);
        arcs.push_back(pl.totalLength);
        return arcs;
    };

    for (auto& ej : j["edges"]) {
        std::string srcId = ej["source"].get<std::string>();
        std::string tgtId = ej["target"].get<std::string>();

        auto si = idToIndex.find(srcId);
        auto ti = idToIndex.find(tgtId);
        if (si == idToIndex.end() || ti == idToIndex.end()) continue;

        int srcIdx = static_cast<int>(si->second);
        int tgtIdx = static_cast<int>(ti->second);
        const Node& src = nodes[srcIdx];
        const Node& tgt = nodes[tgtIdx];

        if (wasCrossingMode) {
            auto key = std::make_pair(std::min(srcIdx, tgtIdx),
                                      std::max(srcIdx, tgtIdx));
            auto ecIt = edgeToChain.find(key);
            if (ecIt != edgeToChain.end()) {
            int ci = ecIt->second;
            const auto& pl = chainPolylines[ci];
            auto bendArcs = getBendArcs(pl);

            const auto& tMap = chainNodeT[ci];
            auto itSrc = tMap.find(srcIdx);
            auto itTgt = tMap.find(tgtIdx);
            if (itSrc != tMap.end() && itTgt != tMap.end()) {
                double tA = itSrc->second;
                double tB = itTgt->second;
                    bool forward = (tA <= tB);
                    double tLo = std::min(tA, tB);
                    double tHi = std::max(tA, tB);

                    std::vector<std::pair<double, double>> pts;
                    pts.push_back({src.x, src.y});

                    std::vector<std::pair<double, double>> interiorBends;
                    for (size_t k = 0; k < bendArcs.size(); ++k) {
                        if (bendArcs[k] > tLo + 1e-9 && bendArcs[k] < tHi - 1e-9)
                            interiorBends.push_back(pl.bendPoints[k]);
                    }
                    if (!forward)
                        std::reverse(interiorBends.begin(), interiorBends.end());
                    for (auto& bp : interiorBends)
                        pts.push_back(bp);

                    pts.push_back({tgt.x, tgt.y});

                    json polyArr = json::array();
                    for (auto& [px, py] : pts)
                        polyArr.push_back(json{{"x", px}, {"y", py}});
                    ej["polyline"] = polyArr;
                    continue;
                }
            }
        }

        // Default: simple 2-point polyline (non-crossing mode or non-chain edge)
        ej["polyline"] = json::array({
            json{{"x", src.x}, {"y", src.y}},
            json{{"x", tgt.x}, {"y", tgt.y}}
        });
    }

    // Write
    std::filesystem::create_directories(std::filesystem::path(outPath).parent_path());
    std::ofstream ofs(outPath);
    ofs << j.dump(2);

    std::cout << "[UniformOptimizer] Output written to " << outPath << std::endl;
}

} // namespace Metro
