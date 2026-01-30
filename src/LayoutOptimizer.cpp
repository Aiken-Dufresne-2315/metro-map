#include "LayoutOptimizer.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <queue>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <chrono>
#include <iomanip>
#include <mutex>
#include <filesystem>

#include "MapFileReader.h"
#include "Commons.h"

#include <gurobi_c++.h>
#include <nlohmann/json.hpp>

namespace Metro {

namespace {
    using json = nlohmann::json;

    std::vector<std::string> splitLines(const std::string& s) {
        std::vector<std::string> out;
        std::stringstream ss(s);
        std::string item;
        while (std::getline(ss, item, ',')) {
            if (!item.empty()) out.push_back(item);
        }
        return out;
    }

    double chebyshev(double x1, double y1, double x2, double y2) {
        return std::max(std::fabs(x1 - x2), std::fabs(y1 - y2));
    }

    // global mutex for progress logging callback
    std::mutex gProgressLogMutex;
}

LayoutOptimizer::LayoutOptimizer(const std::string& inputJsonPath): 
    inputPath(inputJsonPath) {
    loadJson();
}

void LayoutOptimizer::loadJson() {
    std::vector<BaseVertexProperty> vprops;
    std::vector<BaseEdgeProperty> eprops;

    if (!readJSONFile(inputPath, vprops, eprops, lineColors)) {
        throw std::runtime_error("Failed to read JSON input: " + inputPath);
    }

    str2uid = getLastStrID2UID();
    uid2str = getLastUID2StrID();

    std::unordered_map<unsigned int, int> uidToIdx;
    nodes.reserve(vprops.size());

    for (size_t i = 0; i < vprops.size(); ++i) {
        const auto& vp = vprops[i];
        unsigned int uid = vp.getID();
        std::string sid = (uid < uid2str.size()) ? uid2str[uid] : std::to_string(uid);
        Node n{sid, uid, vp.getName(), vp.getCoord().x(), vp.getCoord().y(), 0, 0};
        nodes.push_back(n);
        uidToIdx[uid] = static_cast<int>(i);
    }

    edges.reserve(eprops.size());
    for (const auto& ep : eprops) {
        int uIdx = uidToIdx[ep.Source().getID()];
        int vIdx = uidToIdx[ep.Target().getID()];
        Edge e;
        e.u = uIdx;
        e.v = vIdx;
        e.lineStr = ep.LineID();
        e.lines = splitLines(ep.LineID());
        e.w = ep.Weight();
        edges.push_back(e);
    }

    // Compute d = average Chebyshev of original edges
    double sum = 0.0;
    int cnt = 0;
    for (const auto& e : edges) {
        const auto& a = nodes[e.u];
        const auto& b = nodes[e.v];
        double dist = chebyshev(a.ox, a.oy, b.ox, b.oy);
        if (dist > 0) {
            sum += dist;
            ++cnt;
        }
    }
    d = (cnt > 0) ? sum / cnt : 1.0;
    if (d <= 1e-9) d = 1.0;
}

void LayoutOptimizer::buildGrid(double paddingMult) {
    double minX = nodes.empty() ? 0.0 : nodes[0].ox;
    double maxX = minX;
    double minY = nodes.empty() ? 0.0 : nodes[0].oy;
    double maxY = minY;

    for (const auto& n : nodes) {
        minX = std::min(minX, n.ox);
        maxX = std::max(maxX, n.ox);
        minY = std::min(minY, n.oy);
        maxY = std::max(maxY, n.oy);
    }

    double pad = paddingMult * d;
    gxMin = static_cast<int>(std::floor((minX - pad) / d));
    gxMax = static_cast<int>(std::ceil((maxX + pad) / d));
    gyMin = static_cast<int>(std::floor((minY - pad) / d));
    gyMax = static_cast<int>(std::ceil((maxY + pad) / d));

    for (auto& n : nodes) {
        n.gx0 = static_cast<int>(std::llround(n.ox / d));
        n.gy0 = static_cast<int>(std::llround(n.oy / d));
    }

    // constraint here?
}

void LayoutOptimizer::buildLinePaths() {
    // Build adjacency per line
    std::unordered_map<std::string, std::unordered_map<int, std::vector<int>>> adj;
    std::unordered_map<std::string, std::unordered_map<int, int>> deg;

    for (size_t ei = 0; ei < edges.size(); ++ei) {
        const auto& e = edges[ei];
        if (e.lines.empty()) {
            // assign to a pseudo line "__all" to keep bends minimal impact
            adj["__all"][e.u].push_back(static_cast<int>(ei));
            adj["__all"][e.v].push_back(static_cast<int>(ei));
            deg["__all"][e.u]++;
            deg["__all"][e.v]++;
            continue;
        }
        for (const auto& lid : e.lines) {
            adj[lid][e.u].push_back(static_cast<int>(ei));
            adj[lid][e.v].push_back(static_cast<int>(ei));
            deg[lid][e.u]++;
            deg[lid][e.v]++;
        }
    }

    linePaths.clear();

    for (auto& kv : adj) {
        const std::string& lid = kv.first;
        auto& a = kv.second;
        auto& dmap = deg[lid];

        std::unordered_set<int> usedEdges;
        for (auto& p : a) {
            for (int ei : p.second) {
                usedEdges.insert(ei);
            }
        }

        // find endpoints (deg==1) to start paths; if none, pick any for cycle
        std::queue<int> seeds;
        for (auto& p : dmap) {
            if (p.second == 1) seeds.push(p.first);
        }
        if (seeds.empty() && !dmap.empty()) {
            seeds.push(dmap.begin()->first);
        }

        auto startWalk = [&](int start) {
            LinePath path;
            path.lineId = lid;
            int cur = start;
            while (true) {
                path.verts.push_back(cur);
                int nextEdge = -1;
                for (int ei : a[cur]) {
                    if (usedEdges.count(ei)) {
                        nextEdge = ei;
                        break;
                    }
                }
                if (nextEdge == -1) break;
                usedEdges.erase(nextEdge);
                const auto& e = edges[nextEdge];
                int nxt = (e.u == cur) ? e.v : e.u;
                cur = nxt;
            }
            if (path.verts.size() >= 2) linePaths.push_back(path);
        };

        while (!seeds.empty()) {
            int start = seeds.front();
            seeds.pop();
            if (!a.count(start)) continue;
            startWalk(start);
        }

        // Handle cycles or remaining components
        while (!usedEdges.empty()) {
            int ei = *usedEdges.begin();
            const auto& e = edges[ei];
            int start = e.u;
            startWalk(start);
        }
    }
}

void LayoutOptimizer::buildAndSolveModel(const OptimizeConfig& cfg) {
    buildGrid(cfg.paddingMultiplier);
    buildLinePaths();

    GRBEnv env = GRBEnv(true);
    env.set(GRB_IntParam_OutputFlag, 1);
    env.start();

    GRBModel model(env);
    model.set(GRB_StringAttr_ModelName, "metro_layout");
    
    model.set(GRB_DoubleParam_TimeLimit, 180.0);
    model.set(GRB_DoubleParam_MIPGap, 0.16);

    // also write full Gurobi log to file for offline inspection
    try {
        model.set(GRB_StringParam_LogFile, "output/gurobi.log");
    } catch (...) {
    }
    
    std::cout << "[Optimizer] Starting Gurobi model build..." << std::endl;

    // Ensure output directory exists for progress log
    try {
        std::filesystem::create_directories("output");
    } catch (...) {
        // ignore
    }

    // Callback to periodically log solver progress (every ~5s)
    class ProgressCallback : public GRBCallback {
    public:
        ProgressCallback(const std::string& path)
            : lastPrint(std::chrono::steady_clock::now()), lastSolCount(0), lastNodeCount(0), ofs(path, std::ios::app) {}

    protected:
        void callback() override {
            try {
                if (where == GRB_CB_MIP) {
                    double objbst = getDoubleInfo(GRB_CB_MIP_OBJBST);
                    double objbnd = getDoubleInfo(GRB_CB_MIP_OBJBND);
                    double runtime = getDoubleInfo(GRB_CB_RUNTIME);
                    long nodecnt = getIntInfo(GRB_CB_MIP_NODCNT);
                    int solcnt = getIntInfo(GRB_CB_MIP_SOLCNT);
                    double gap = 0.0;
                    if (std::isfinite(objbst) && std::isfinite(objbnd) && objbst != 0.0) {
                        gap = std::fabs(objbst - objbnd) / std::abs(objbst) * 100.0;
                    }
                    auto now = std::chrono::steady_clock::now();
                    bool shouldPrint = false;
                    if (solcnt != lastSolCount) shouldPrint = true;
                    if (std::llabs(nodecnt - lastNodeCount) >= 200) shouldPrint = true;
                    if (std::chrono::duration_cast<std::chrono::seconds>(now - lastPrint).count() >= 5) shouldPrint = true;
                    if (shouldPrint) {
                        std::ostringstream ss;
                        ss << std::fixed << std::setprecision(4);
                        ss << "[Gurobi CB] time=" << runtime << "s nodes=" << nodecnt << " sols=" << solcnt
                           << " best=" << objbst << " bound=" << objbnd << " gap=" << gap << "%\n";
                        std::string s = ss.str();
                        std::lock_guard<std::mutex> lg(gProgressLogMutex);
                        std::cout << s;
                        std::cout.flush();
                        if (ofs.is_open()) { ofs << s; ofs.flush(); }
                        lastPrint = now;
                        lastSolCount = solcnt;
                        lastNodeCount = nodecnt;
                    }
                }
            } catch (...) {
                // swallow any callback exceptions
            }
        }

    private:
        std::chrono::steady_clock::time_point lastPrint;
        int lastSolCount;
        long lastNodeCount;
        std::ofstream ofs;
    };

    ProgressCallback progCb("output/progress.log");
    model.setCallback(&progCb);

    // direction deltas
    const int dirNum = 8;
    const int dxs[dirNum] = {-1, 1, 0, 0, -1, -1, 1, 1};
    const int dys[dirNum] = {0, 0, -1, 1, -1, 1, -1, 1};
    const bool isDiag[dirNum] = {false, false, false, false, true, true, true, true};

    // Node vars
    std::vector<GRBVar> xVar(nodes.size());
    std::vector<GRBVar> yVar(nodes.size());

    for (size_t i = 0; i < nodes.size(); ++i) {
        xVar[i] = model.addVar(gxMin, gxMax, 0.0, GRB_INTEGER, "x_" + std::to_string(i));
        yVar[i] = model.addVar(gyMin, gyMax, 0.0, GRB_INTEGER, "y_" + std::to_string(i));
    }

    // Edge direction vars
    std::vector<std::array<GRBVar, dirNum>> edgeDir(edges.size());
    for (size_t ei = 0; ei < edges.size(); ++ei) {
        for (int k = 0; k < dirNum; ++k) {
            edgeDir[ei][k] = model.addVar(0.0, 1.0, 0.0, GRB_BINARY, "dir_" + std::to_string(ei) + "_" + std::to_string(k));
        }
    }

    model.update();

    // Constraints: edge octilinear (direction only, variable length)
    for (size_t ei = 0; ei < edges.size(); ++ei) {
        const auto& e = edges[ei];
        // sum dir = 1: exactly one direction chosen
        GRBLinExpr sumDir = 0;
        for (int k = 0; k < dirNum; ++k) {
            sumDir += edgeDir[ei][k];
        }
        model.addConstr(sumDir == 1, "sumdir_" + std::to_string(ei));

        // Use indicator constraints to enforce direction without fixing length
        GRBLinExpr xd = xVar[e.v] - xVar[e.u];
        GRBLinExpr yd = yVar[e.v] - yVar[e.u];

        for (int k = 0; k < dirNum; ++k) {
            int dx = dxs[k];
            int dy = dys[k];
            std::string suffix = "_" + std::to_string(ei) + "_" + std::to_string(k);

            // x direction constraints
            if (dx == 0) {
                // Horizontal: xd must be 0
                model.addGenConstrIndicator(edgeDir[ei][k], 1, xd, GRB_EQUAL, 0.0, "xd0" + suffix);
            } else if (dx == 1) {
                // Positive x: xd >= 1
                model.addGenConstrIndicator(edgeDir[ei][k], 1, xd, GRB_GREATER_EQUAL, 1.0, "xdp" + suffix);
            } else { // dx == -1
                // Negative x: xd <= -1
                model.addGenConstrIndicator(edgeDir[ei][k], 1, xd, GRB_LESS_EQUAL, -1.0, "xdn" + suffix);
            }

            // y direction constraints
            if (dy == 0) {
                // Vertical: yd must be 0
                model.addGenConstrIndicator(edgeDir[ei][k], 1, yd, GRB_EQUAL, 0.0, "yd0" + suffix);
            } else if (dy == 1) {
                // Positive y: yd >= 1
                model.addGenConstrIndicator(edgeDir[ei][k], 1, yd, GRB_GREATER_EQUAL, 1.0, "ydp" + suffix);
            } else { // dy == -1
                // Negative y: yd <= -1
                model.addGenConstrIndicator(edgeDir[ei][k], 1, yd, GRB_LESS_EQUAL, -1.0, "ydn" + suffix);
            }

            // Diagonal directions: |xd| = |yd|
            if (isDiag[k]) {
                if (dx == dy) {
                    // Directions (1,1) or (-1,-1): xd = yd
                    model.addGenConstrIndicator(edgeDir[ei][k], 1, xd - yd, GRB_EQUAL, 0.0, "diag" + suffix);
                } else {
                    // Directions (1,-1) or (-1,1): xd = -yd
                    model.addGenConstrIndicator(edgeDir[ei][k], 1, xd + yd, GRB_EQUAL, 0.0, "diag" + suffix);
                }
            }
        }
    }

    // // Constraints: edges from same node but different lines should use different directions
    // // This prevents visual overlap of non-shared edges
    // int edgeOverlapConstraints = 0;
    // std::unordered_map<int, std::vector<int>> nodeToEdges;
    // for (size_t ei = 0; ei < edges.size(); ++ei) {
    //     nodeToEdges[edges[ei].u].push_back(static_cast<int>(ei));
    //     nodeToEdges[edges[ei].v].push_back(static_cast<int>(ei));
    // }
    // for (const auto& kv : nodeToEdges) {
    //     const auto& edgeList = kv.second;
    //     if (edgeList.size() < 2) continue;
    //     // For each pair of edges at this node
    //     for (size_t i = 0; i < edgeList.size(); ++i) {
    //         for (size_t j = i + 1; j < edgeList.size(); ++j) {
    //             int e1 = edgeList[i];
    //             int e2 = edgeList[j];
    //             // Check if edges share any line
    //             bool shareLines = false;
    //             for (const auto& l1 : edges[e1].lines) {
    //                 for (const auto& l2 : edges[e2].lines) {
    //                     if (l1 == l2) { shareLines = true; break; }
    //                 }
    //                 if (shareLines) break;
    //             }
    //             // If edges don't share any line, they must use different directions
    //             if (!shareLines) {
    //                 edgeOverlapConstraints++;
    //                 // For each direction k: edgeDir[e1][k] + edgeDir[e2][k] <= 1
    //                 for (int k = 0; k < dirNum; ++k) {
    //                     model.addConstr(edgeDir[e1][k] + edgeDir[e2][k] <= 1,
    //                         "diffdir_" + std::to_string(e1) + "_" + std::to_string(e2) + "_" + std::to_string(k));
    //                 }
    //             }
    //         }
    //     }
    // }
    // std::cout << "[Optimizer] Edge direction constraints: " << edgeOverlapConstraints << " pairs" << std::endl;

    // NOTE: Node non-overlap constraints temporarily disabled due to causing infeasibility
    // The grid is too dense for all proximity pairs to be non-overlapping
    // TODO: Consider post-processing to detect and fix overlaps, or use soft constraints
    std::cout << "[Optimizer] Node non-overlap constraints: DISABLED (for feasibility)" << std::endl;

    // NOTE: Node-edge collinearity constraints temporarily disabled due to causing infeasibility
    // TODO: Implement as soft constraints (penalty in objective) instead of hard constraints
    std::cout << "[Optimizer] Node-edge collinearity constraints: DISABLED (for feasibility)" << std::endl;

    // Bend variables
    std::vector<GRBVar> bendVars;
    for (const auto& lp : linePaths) {
        if (lp.verts.size() < 3) continue;
        for (size_t i = 1; i + 1 < lp.verts.size(); ++i) {
            // find edges (v[i-1], v[i]) and (v[i], v[i+1])
            int a = lp.verts[i - 1];
            int b = lp.verts[i];
            int c = lp.verts[i + 1];
            int e1 = -1, e2 = -1;
            for (size_t ei = 0; ei < edges.size(); ++ei) {
                const auto& e = edges[ei];
                if ((e.u == a && e.v == b) || (e.u == b && e.v == a)) e1 = static_cast<int>(ei);
                if ((e.u == b && e.v == c) || (e.u == c && e.v == b)) e2 = static_cast<int>(ei);
            }
            if (e1 == -1 || e2 == -1) continue;

            // sameAny binary
            GRBVar sameAny = model.addVar(0.0, 1.0, 0.0, GRB_BINARY, "same_" + std::to_string(e1) + "_" + std::to_string(e2));
            std::vector<GRBVar> sVars(dirNum);
            for (int k = 0; k < dirNum; ++k) {
                sVars[k] = model.addVar(0.0, 1.0, 0.0, GRB_BINARY, "and_" + std::to_string(e1) + "_" + std::to_string(e2) + "_" + std::to_string(k));
                model.addConstr(sVars[k] <= edgeDir[e1][k]);
                model.addConstr(sVars[k] <= edgeDir[e2][k]);
                model.addConstr(sVars[k] >= edgeDir[e1][k] + edgeDir[e2][k] - 1);
            }
            GRBLinExpr sumAnd = 0;
            for (auto& sv : sVars) sumAnd += sv;
            model.addConstr(sameAny == sumAnd);

            GRBVar bend = model.addVar(0.0, 1.0, 0.0, GRB_BINARY, "bend_" + std::to_string(e1) + "_" + std::to_string(e2));
            model.addConstr(bend + sameAny == 1);
            bendVars.push_back(bend);
        }
    }

    // Objective
    GRBQuadExpr obj = 0;
    // displacement (quadratic: squared Euclidean distance)
    for (size_t i = 0; i < nodes.size(); ++i) {
        int gx0 = nodes[i].gx0;
        int gy0 = nodes[i].gy0;
        GRBLinExpr dx = xVar[i] - gx0;
        GRBLinExpr dy = yVar[i] - gy0;
        obj += cfg.w.disp * (dx * dx + dy * dy);
    }
    // bends
    for (auto& b : bendVars) {
        obj += cfg.w.bend * b;
    }

    model.setObjective(obj, GRB_MINIMIZE);
    
    std::cout << "[Optimizer] Model built. Starting optimization..." << std::endl;
    std::cout.flush();
    
    model.optimize();
    
    std::cout << "[Optimizer] Optimization finished." << std::endl;
    
    int status = model.get(GRB_IntAttr_Status);
    std::cout << "[Optimizer] Gurobi status: " << status << std::endl;
    // Accept optimal, suboptimal, or any solution where we have a feasible result
    if (status != GRB_OPTIMAL && status != GRB_SUBOPTIMAL && status != GRB_TIME_LIMIT && status != GRB_INTERRUPTED) {
        throw std::runtime_error("Gurobi failed to find a solution");
    }
    
    // Check if we have a feasible solution
    int solCount = model.get(GRB_IntAttr_SolCount);
    std::cout << "[Optimizer] Solutions found: " << solCount << std::endl;
    if (solCount == 0) {
        throw std::runtime_error("Gurobi terminated without finding any feasible solution");
    }
    
    double objVal = model.get(GRB_DoubleAttr_ObjVal);
    std::cout << "[Optimizer] Best objective value: " << objVal << std::endl;

    // Extract solution
    std::cout << "[Optimizer] Extracting solution..." << std::endl;
    for (size_t i = 0; i < nodes.size(); ++i) {
        nodes[i].xVal = xVar[i].get(GRB_DoubleAttr_X);
        nodes[i].yVal = yVar[i].get(GRB_DoubleAttr_X);
    }
    for (size_t ei = 0; ei < edges.size(); ++ei) {
        int dirChosen = -1;
        for (int k = 0; k < dirNum; ++k) {
            if (edgeDir[ei][k].get(GRB_DoubleAttr_X) > 0.5) {
                dirChosen = k;
                break;
            }
        }
        edges[ei].dirIndex = dirChosen;
    }
    std::cout << "[Optimizer] Solution extraction complete." << std::endl;
}

void LayoutOptimizer::solve(const OptimizeConfig& cfg) {
    buildAndSolveModel(cfg);
}

void LayoutOptimizer::writeJson(const std::string& outPath) const {
    json j;
    j["nodes"] = json::array();
    j["edges"] = json::array();
    j["lines"] = json::array();

    for (const auto& n : nodes) {
        json nj;
        nj["id"] = n.sid;
        nj["label"] = n.name;
        nj["metadata"] = { {"x", n.xVal * d}, {"y", n.yVal * d} };
        j["nodes"].push_back(nj);
    }

    for (size_t ei = 0; ei < edges.size(); ++ei) {
        const auto& e = edges[ei];
        const auto& u = nodes[e.u];
        const auto& v = nodes[e.v];
        json ej;
        ej["source"] = u.sid;
        ej["target"] = v.sid;
        ej["relation"] = "subway";
        json meta;
        meta["time"] = e.w;
        meta["lines"] = json::array();
        for (const auto& lid : e.lines) meta["lines"].push_back(lid);
        ej["metadata"] = meta;
        // polyline: two points (endpoints) since edge is atomic
        ej["polyline"] = json::array({
            json{{"x", u.xVal * d}, {"y", u.yVal * d}},
            json{{"x", v.xVal * d}, {"y", v.yVal * d}}
        });
        j["edges"].push_back(ej);
    }

    for (const auto& lc : lineColors) {
        json lj;
        lj["id"] = lc.first;
        lj["color"] = lc.second;
        lj["group"] = nullptr;
        j["lines"].push_back(lj);
    }

    std::ofstream ofs(outPath);
    ofs << j.dump(2);
}

} // namespace Metro
