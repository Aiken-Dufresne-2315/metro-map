#include "OctilinearOptimizer.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <sstream>

#include <gurobi_c++.h>
#include <nlohmann/json.hpp>

namespace Metro {

namespace {
    using json = nlohmann::json;

    constexpr double kPi() { return 3.14159265358979323846; }
}

OctilinearOptimizer::OctilinearOptimizer(const std::string& preprocessedJsonPath)
    : inputPath(preprocessedJsonPath) {
    loadJson();
    computeAverageStep();
    buildBounds();
}

void OctilinearOptimizer::loadJson() {
    std::ifstream ifs(inputPath);
    if (!ifs.is_open()) {
        throw std::runtime_error("Cannot open input file: " + inputPath);
    }

    json j;
    ifs >> j;

    nodes.clear();
    idToIndex.clear();
    edges.clear();
    sections.clear();
    lineColors.clear();

    if (!j.contains("nodes") || !j["nodes"].is_array()) {
        throw std::runtime_error("Input JSON missing nodes array");
    }

    for (const auto& node : j["nodes"]) {
        Node n;
        n.id = node["id"].get<std::string>();
        n.name = node.value("label", std::string(""));
        n.x0 = node["metadata"]["x"].get<double>();
        n.y0 = node["metadata"]["y"].get<double>();
        idToIndex[n.id] = nodes.size();
        nodes.push_back(n);
    }

    if (!nodes.empty()) {
        minX = maxX = nodes[0].x0;
        minY = maxY = nodes[0].y0;
    }
    for (const auto& n : nodes) {
        minX = std::min(minX, n.x0);
        maxX = std::max(maxX, n.x0);
        minY = std::min(minY, n.y0);
        maxY = std::max(maxY, n.y0);
    }

    if (j.contains("edges")) {
        for (const auto& e : j["edges"]) {
            Edge ed;
            ed.sourceId = e["source"].get<std::string>();
            ed.targetId = e["target"].get<std::string>();
            ed.weight = e.contains("metadata") && e["metadata"].contains("time")
                ? e["metadata"]["time"].get<double>() : 1.0;
            if (e.contains("metadata") && e["metadata"].contains("lines")) {
                for (const auto& ln : e["metadata"]["lines"]) {
                    ed.lines.push_back(ln.get<std::string>());
                }
            }
            edges.push_back(ed);
        }
    }

    if (j.contains("sections")) {
        for (const auto& s : j["sections"]) {
            Section sec;
            sec.id = s["id"].get<std::string>();
            sec.color = s.value("color", std::string("#000000"));
            sec.sourceId = s["sourceID"].get<std::string>();
            sec.targetId = s["targetID"].get<std::string>();
            sec.lineId = s.value("lineID", std::string(""));
            if (s.contains("vertexIDs")) {
                for (const auto& vid : s["vertexIDs"]) {
                    sec.vertexIds.push_back(vid.get<std::string>());
                }
            }
            sections.push_back(std::move(sec));
        }
    }

    if (j.contains("lines")) {
        for (const auto& l : j["lines"]) {
            std::string lid = l["id"].get<std::string>();
            std::string color = l.value("color", std::string("#000000"));
            lineColors[lid] = color;
        }
    }

    for (const auto& sec : sections) {
        auto itS = idToIndex.find(sec.sourceId);
        auto itT = idToIndex.find(sec.targetId);
        if (itS != idToIndex.end()) nodes[itS->second].movable = true;
        if (itT != idToIndex.end()) nodes[itT->second].movable = true;
    }

    solvedCoords.assign(nodes.size(), {0.0, 0.0});
    solvedDirIndex.assign(sections.size(), -1);
}

void OctilinearOptimizer::computeAverageStep() {
    double sum = 0.0;
    int cnt = 0;
    for (const auto& e : edges) {
        auto itS = idToIndex.find(e.sourceId);
        auto itT = idToIndex.find(e.targetId);
        if (itS == idToIndex.end() || itT == idToIndex.end()) continue;
        const auto& a = nodes[itS->second];
        const auto& b = nodes[itT->second];
        double dist = chebyshev(a.x0, a.y0, b.x0, b.y0);
        if (dist > 0) {
            sum += dist;
            ++cnt;
        }
    }
    d = (cnt > 0) ? sum / cnt : 1.0;
    if (d <= 1e-6) d = 1.0;
}

void OctilinearOptimizer::buildBounds() {
    if (nodes.empty()) return;
    double pad = 5.0 * d;
    minX -= pad;
    maxX += pad;
    minY -= pad;
    maxY += pad;
}

void OctilinearOptimizer::buildNeighborMap(double radius) {
    neighborMap.assign(nodes.size(), {});
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (!nodes[i].movable) continue;
        for (size_t j = i + 1; j < nodes.size(); ++j) {
            if (!nodes[j].movable) continue;
            double dist = chebyshev(nodes[i].x0, nodes[i].y0, nodes[j].x0, nodes[j].y0);
            if (dist <= radius) {
                neighborMap[i].push_back(static_cast<int>(j));
                neighborMap[j].push_back(static_cast<int>(i));
            }
        }
    }
}

void OctilinearOptimizer::buildIncidents() {
    incidents.assign(nodes.size(), {});
    for (size_t si = 0; si < sections.size(); ++si) {
        const auto& sec = sections[si];
        auto itS = idToIndex.find(sec.sourceId);
        auto itT = idToIndex.find(sec.targetId);
        if (itS == idToIndex.end() || itT == idToIndex.end()) continue;
        int sIdx = static_cast<int>(itS->second);
        int tIdx = static_cast<int>(itT->second);
        double dx = nodes[tIdx].x0 - nodes[sIdx].x0;
        double dy = nodes[tIdx].y0 - nodes[sIdx].y0;
        Incident incS;
        incS.sectionIdx = static_cast<int>(si);
        incS.asSource = true;
        incS.otherNode = tIdx;
        incS.angle = angleRadians(dx, dy);
        incidents[sIdx].push_back(incS);

        Incident incT;
        incT.sectionIdx = static_cast<int>(si);
        incT.asSource = false;
        incT.otherNode = sIdx;
        incT.angle = angleRadians(-dx, -dy);
        incidents[tIdx].push_back(incT);
    }

    for (auto& vec : incidents) {
        std::sort(vec.begin(), vec.end(), [](const Incident& a, const Incident& b) {
            return a.angle < b.angle;
        });
    }
}

void OctilinearOptimizer::solve(const Config& cfg) {
    buildNeighborMap(cfg.neighborRadiusFactor * d);
    buildIncidents();

    GRBEnv env = GRBEnv(true);
    env.set(GRB_IntParam_OutputFlag, 1);
    env.start();

    GRBModel model(env);
    model.set(GRB_StringAttr_ModelName, "octilinear_optimizer");
    model.set(GRB_DoubleParam_TimeLimit, cfg.timeLimitSec);
    model.set(GRB_DoubleParam_MIPGap, cfg.mipGap);

    if (cfg.logToFile) {
        try {
            std::filesystem::create_directories("output");
            model.set(GRB_StringParam_LogFile, "output/octilinear.log");
        } catch (...) {
        }
    }

    const int dirNum = 8;
    const double eps = 0.01 * d;  // small tolerance for equality

    std::vector<GRBVar> xVar(nodes.size());
    std::vector<GRBVar> yVar(nodes.size());

    for (size_t i = 0; i < nodes.size(); ++i) {
        double lbx = minX, ubx = maxX;
        double lby = minY, uby = maxY;
        if (!nodes[i].movable) {
            lbx = ubx = nodes[i].x0;
            lby = uby = nodes[i].y0;
        }
        xVar[i] = model.addVar(lbx, ubx, 0.0, GRB_CONTINUOUS, "x_" + std::to_string(i));
        yVar[i] = model.addVar(lby, uby, 0.0, GRB_CONTINUOUS, "y_" + std::to_string(i));
    }

    std::vector<std::array<GRBVar, dirNum>> dirVar(sections.size());
    for (size_t si = 0; si < sections.size(); ++si) {
        for (int k = 0; k < dirNum; ++k) {
            dirVar[si][k] = model.addVar(0.0, 1.0, 0.0, GRB_BINARY, "dir_" + std::to_string(si) + "_" + std::to_string(k));
        }
    }

    model.update();

    for (size_t si = 0; si < sections.size(); ++si) {
        auto itS = idToIndex.find(sections[si].sourceId);
        auto itT = idToIndex.find(sections[si].targetId);
        if (itS == idToIndex.end() || itT == idToIndex.end()) continue;
        int sIdx = static_cast<int>(itS->second);
        int tIdx = static_cast<int>(itT->second);

        GRBLinExpr sumDir = 0;
        for (int k = 0; k < dirNum; ++k) sumDir += dirVar[si][k];
        model.addConstr(sumDir == 1, "sumdir_" + std::to_string(si));

        GRBLinExpr dx = xVar[tIdx] - xVar[sIdx];
        GRBLinExpr dy = yVar[tIdx] - yVar[sIdx];

        // Direction constraints using indicator constraints (more reliable than Big-M)
        // Sector 0: East (0°): dx > 0, dy = 0
        model.addGenConstrIndicator(dirVar[si][0], 1, dx, GRB_GREATER_EQUAL, eps, "dir0_dx_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][0], 1, dy, GRB_LESS_EQUAL, eps, "dir0_dyU_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][0], 1, dy, GRB_GREATER_EQUAL, -eps, "dir0_dyL_" + std::to_string(si));

        // Sector 1: NE (45°): dx > 0, dy > 0, dx = dy
        model.addGenConstrIndicator(dirVar[si][1], 1, dx, GRB_GREATER_EQUAL, eps, "dir1_dx_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][1], 1, dy, GRB_GREATER_EQUAL, eps, "dir1_dy_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][1], 1, dx - dy, GRB_LESS_EQUAL, eps, "dir1_eqU_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][1], 1, dx - dy, GRB_GREATER_EQUAL, -eps, "dir1_eqL_" + std::to_string(si));

        // Sector 2: South (270°): dx = 0, dy < 0
        model.addGenConstrIndicator(dirVar[si][2], 1, dy, GRB_LESS_EQUAL, -eps, "dir2_dy_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][2], 1, dx, GRB_LESS_EQUAL, eps, "dir2_dxU_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][2], 1, dx, GRB_GREATER_EQUAL, -eps, "dir2_dxL_" + std::to_string(si));

        // Sector 3: North (90°): dx = 0, dy > 0
        model.addGenConstrIndicator(dirVar[si][3], 1, dy, GRB_GREATER_EQUAL, eps, "dir3_dy_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][3], 1, dx, GRB_LESS_EQUAL, eps, "dir3_dxU_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][3], 1, dx, GRB_GREATER_EQUAL, -eps, "dir3_dxL_" + std::to_string(si));

        // Sector 4: West (180°): dx < 0, dy = 0
        model.addGenConstrIndicator(dirVar[si][4], 1, dx, GRB_LESS_EQUAL, -eps, "dir4_dx_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][4], 1, dy, GRB_LESS_EQUAL, eps, "dir4_dyU_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][4], 1, dy, GRB_GREATER_EQUAL, -eps, "dir4_dyL_" + std::to_string(si));

        // Sector 5: NW (135°): dx < 0, dy > 0, -dx = dy
        model.addGenConstrIndicator(dirVar[si][5], 1, dx, GRB_LESS_EQUAL, -eps, "dir5_dx_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][5], 1, dy, GRB_GREATER_EQUAL, eps, "dir5_dy_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][5], 1, dx + dy, GRB_LESS_EQUAL, eps, "dir5_eqU_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][5], 1, dx + dy, GRB_GREATER_EQUAL, -eps, "dir5_eqL_" + std::to_string(si));

        // Sector 6: SW (225°): dx < 0, dy < 0, dx = dy
        model.addGenConstrIndicator(dirVar[si][6], 1, dx, GRB_LESS_EQUAL, -eps, "dir6_dx_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][6], 1, dy, GRB_LESS_EQUAL, -eps, "dir6_dy_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][6], 1, dx - dy, GRB_LESS_EQUAL, eps, "dir6_eqU_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][6], 1, dx - dy, GRB_GREATER_EQUAL, -eps, "dir6_eqL_" + std::to_string(si));

        // Sector 7: SE (315°): dx > 0, dy < 0, dx = -dy
        model.addGenConstrIndicator(dirVar[si][7], 1, dx, GRB_GREATER_EQUAL, eps, "dir7_dx_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][7], 1, dy, GRB_LESS_EQUAL, -eps, "dir7_dy_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][7], 1, dx + dy, GRB_LESS_EQUAL, eps, "dir7_eqU_" + std::to_string(si));
        model.addGenConstrIndicator(dirVar[si][7], 1, dx + dy, GRB_GREATER_EQUAL, -eps, "dir7_eqL_" + std::to_string(si));
    }

    if (cfg.enableSpacing) {
        for (size_t i = 0; i < neighborMap.size(); ++i) {
            for (int j : neighborMap[i]) {
                if (static_cast<int>(i) >= j) continue;
                GRBVar t = model.addVar(0.0, GRB_INFINITY, 0.0, GRB_CONTINUOUS,
                                        "cheb_" + std::to_string(i) + "_" + std::to_string(j));
                model.addConstr(t >= xVar[i] - xVar[j]);
                model.addConstr(t >= xVar[j] - xVar[i]);
                model.addConstr(t >= yVar[i] - yVar[j]);
                model.addConstr(t >= yVar[j] - yVar[i]);
                model.addConstr(t >= cfg.minSpacingFactor * d);
            }
        }
    }

    auto dirAtNode = [&](int sectionIdx, bool asSource, int sector) -> GRBVar& {
        if (asSource) return dirVar[sectionIdx][sector];
        int flipped = (sector + 4) % dirNum;
        return dirVar[sectionIdx][flipped];
    };

    if (cfg.enableSeparation || cfg.enableCircularOrder) {
    for (size_t vi = 0; vi < incidents.size(); ++vi) {
        const auto& incs = incidents[vi];
        int deg = static_cast<int>(incs.size());
        if (deg < 2) continue;

        if (cfg.enableSeparation) {
        int stepGap = std::max(1, static_cast<int>(std::ceil(cfg.minTurnDeg / 45.0 - 1e-9)));

        // Only enforce separation on consecutive edge pairs (simpler, faster)
        for (int p = 0; p < deg; ++p) {
            int q = (p + 1) % deg;
            double diff = std::fabs(incs[p].angle - incs[q].angle);
            diff = std::min(diff, 2 * kPi() - diff);
            if (diff <= 1e-4) continue;  // parallel edges, skip
            
            // For each direction kA for edge p, forbid directions within stepGap of kA for edge q
            for (int kA = 0; kA < dirNum; ++kA) {
                for (int delta = 0; delta < stepGap; ++delta) {
                    int kBplus = (kA + delta) % dirNum;
                    model.addConstr(dirAtNode(incs[p].sectionIdx, incs[p].asSource, kA)
                                     + dirAtNode(incs[q].sectionIdx, incs[q].asSource, kBplus) <= 1,
                                     "sep_" + std::to_string(vi) + "_" + std::to_string(p) + "_" + std::to_string(kA) + "_" + std::to_string(kBplus));
                    if (delta > 0) {
                        int kBminus = (kA - delta + dirNum) % dirNum;
                        model.addConstr(dirAtNode(incs[p].sectionIdx, incs[p].asSource, kA)
                                         + dirAtNode(incs[q].sectionIdx, incs[q].asSource, kBminus) <= 1,
                                         "sep_" + std::to_string(vi) + "_" + std::to_string(p) + "_" + std::to_string(kA) + "_" + std::to_string(kBminus));
                    }
                }
            }
        }
        } // end enableSeparation

        if (cfg.enableCircularOrder) {
        std::vector<GRBVar> beta(deg);
        GRBLinExpr sumBeta = 0;
        for (int k = 0; k < deg; ++k) {
            beta[k] = model.addVar(0.0, 1.0, 0.0, GRB_BINARY,
                                   "beta_" + std::to_string(vi) + "_" + std::to_string(k));
            sumBeta += beta[k];
        }
        model.addConstr(sumBeta == 1, "beta_sum_" + std::to_string(vi));

        auto sectorExpr = [&](const Incident& inc) {
            GRBLinExpr e = 0;
            for (int k = 0; k < dirNum; ++k) {
                e += k * dirAtNode(inc.sectionIdx, inc.asSource, k);
            }
            return e;
        };

        for (int k = 0; k < deg; ++k) {
            int nxt = (k + 1) % deg;
            GRBLinExpr left = sectorExpr(incs[k]);
            GRBLinExpr right = sectorExpr(incs[nxt]);
            model.addConstr(left <= right - 1 + 8 * beta[k],
                            "order_" + std::to_string(vi) + "_" + std::to_string(k));
        }
        } // end enableCircularOrder
    }
    } // end if enableSeparation || enableCircularOrder

    GRBQuadExpr obj = 0;
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (!nodes[i].movable) continue;
        obj += (xVar[i] - nodes[i].x0) * (xVar[i] - nodes[i].x0);
        obj += (yVar[i] - nodes[i].y0) * (yVar[i] - nodes[i].y0);
    }
    model.setObjective(obj, GRB_MINIMIZE);

    model.optimize();

    int status = model.get(GRB_IntAttr_Status);
    int solCount = model.get(GRB_IntAttr_SolCount);
    if (solCount == 0 || (status != GRB_OPTIMAL && status != GRB_SUBOPTIMAL && status != GRB_TIME_LIMIT)) {
        throw std::runtime_error("Optimizer failed or no feasible solution, status=" + std::to_string(status));
    }

    for (size_t i = 0; i < nodes.size(); ++i) {
        solvedCoords[i].first = xVar[i].get(GRB_DoubleAttr_X);
        solvedCoords[i].second = yVar[i].get(GRB_DoubleAttr_X);
    }

    for (size_t si = 0; si < sections.size(); ++si) {
        int bestIdx = 0;
        double bestVal = dirVar[si][0].get(GRB_DoubleAttr_X);
        for (int k = 1; k < dirNum; ++k) {
            double v = dirVar[si][k].get(GRB_DoubleAttr_X);
            if (v > bestVal) {
                bestVal = v;
                bestIdx = k;
            }
        }
        solvedDirIndex[si] = bestIdx;
    }
}

void OctilinearOptimizer::interpolateInteriorVertices(
    std::unordered_map<std::string, std::pair<double, double>>& coords) const {
    for (const auto& sec : sections) {
        if (sec.vertexIds.size() <= 2) continue;
        auto itS = coords.find(sec.sourceId);
        auto itT = coords.find(sec.targetId);
        if (itS == coords.end() || itT == coords.end()) continue;
        double x1 = itS->second.first;
        double y1 = itS->second.second;
        double x2 = itT->second.first;
        double y2 = itT->second.second;
        size_t n = sec.vertexIds.size();
        for (size_t i = 1; i + 1 < n; ++i) {
            double t = static_cast<double>(i) / static_cast<double>(n - 1);
            coords[sec.vertexIds[i]] = {x1 + t * (x2 - x1), y1 + t * (y2 - y1)};
        }
    }
}

std::pair<int, int> OctilinearOptimizer::dirToSigns(int dirIdx) {
    switch (dirIdx % 8) {
        case 0: return {1, 0};
        case 1: return {1, 1};
        case 2: return {0, -1};
        case 3: return {0, 1};
        case 4: return {-1, 0};
        case 5: return {-1, 1};
        case 6: return {-1, -1};
        case 7: return {1, -1};
        default: return {0, 0};
    }
}

double OctilinearOptimizer::chebyshev(double x1, double y1, double x2, double y2) {
    return std::max(std::fabs(x1 - x2), std::fabs(y1 - y2));
}

double OctilinearOptimizer::angleRadians(double dx, double dy) {
    return std::atan2(dy, dx);
}

void OctilinearOptimizer::writeJson(const std::string& outPath) const {
    nlohmann::json j;
    j["nodes"] = nlohmann::json::array();
    j["edges"] = nlohmann::json::array();
    j["lines"] = nlohmann::json::array();
    j["sections"] = nlohmann::json::array();

    std::unordered_map<std::string, std::pair<double, double>> coordMap;
    for (size_t i = 0; i < nodes.size(); ++i) {
        coordMap[nodes[i].id] = solvedCoords[i];
    }
    interpolateInteriorVertices(coordMap);

    for (size_t i = 0; i < nodes.size(); ++i) {
        nlohmann::json nj;
        nj["id"] = nodes[i].id;
        nj["label"] = nodes[i].name;
        nj["metadata"] = {{"x", coordMap[nodes[i].id].first}, {"y", coordMap[nodes[i].id].second}};
        j["nodes"].push_back(nj);
    }

    for (const auto& e : edges) {
        nlohmann::json ej;
        ej["source"] = e.sourceId;
        ej["target"] = e.targetId;
        ej["relation"] = "subway";
        nlohmann::json meta;
        meta["time"] = e.weight;
        meta["lines"] = nlohmann::json::array();
        for (const auto& ln : e.lines) {
            meta["lines"].push_back(ln);
        }
        ej["metadata"] = meta;

        auto sIt = coordMap.find(e.sourceId);
        auto tIt = coordMap.find(e.targetId);
        double sx = (sIt != coordMap.end()) ? sIt->second.first : 0.0;
        double sy = (sIt != coordMap.end()) ? sIt->second.second : 0.0;
        double tx = (tIt != coordMap.end()) ? tIt->second.first : 0.0;
        double ty = (tIt != coordMap.end()) ? tIt->second.second : 0.0;

        ej["polyline"] = nlohmann::json::array({
            nlohmann::json{{"x", sx}, {"y", sy}},
            nlohmann::json{{"x", tx}, {"y", ty}}
        });
        j["edges"].push_back(ej);
    }

    for (const auto& kv : lineColors) {
        nlohmann::json lj;
        lj["id"] = kv.first;
        lj["color"] = kv.second;
        lj["group"] = nullptr;
        j["lines"].push_back(lj);
    }

    for (size_t si = 0; si < sections.size(); ++si) {
        const auto& sec = sections[si];
        nlohmann::json sj;
        sj["id"] = sec.id;
        sj["color"] = !sec.color.empty() ? sec.color : (lineColors.count(sec.lineId) ? lineColors.at(sec.lineId) : "#000000");
        sj["sourceID"] = sec.sourceId;
        sj["targetID"] = sec.targetId;
        sj["vertexCount"] = static_cast<unsigned int>(sec.vertexIds.size());
        sj["vertexIDs"] = nlohmann::json::array();
        for (const auto& vid : sec.vertexIds) sj["vertexIDs"].push_back(vid);

        int dirIdx = (si < solvedDirIndex.size()) ? solvedDirIndex[si] : 0;
        auto dirSign = dirToSigns(dirIdx);
        sj["direction"] = {dirSign.first, dirSign.second};

        j["sections"].push_back(sj);
    }

    std::filesystem::create_directories(std::filesystem::path(outPath).parent_path());
    std::ofstream ofs(outPath);
    ofs << j.dump(2);
}

} // namespace Metro
