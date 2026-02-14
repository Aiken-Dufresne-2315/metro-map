#include "OctilinearOptimizer.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <stdexcept>
#include <sstream>
#include <unordered_set>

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
    allNodes.clear();
    idToIndex.clear();
    allIdToIndex.clear();
    edges.clear();
    sections.clear();
    lineColors.clear();

    // First, load sections to identify endpoints
    std::unordered_set<std::string> endpointIds;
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
            
            // Collect section endpoints BEFORE moving
            endpointIds.insert(sec.sourceId);
            endpointIds.insert(sec.targetId);
            
            sections.push_back(std::move(sec));
        }
    }

    if (!j.contains("nodes") || !j["nodes"].is_array()) {
        throw std::runtime_error("Input JSON missing nodes array");
    }

    // Load ALL nodes for output purposes
    for (const auto& node : j["nodes"]) {
        Node n;
        n.id = node["id"].get<std::string>();
        n.name = node.value("label", std::string(""));
        n.x0 = node["metadata"]["x"].get<double>();
        n.y0 = node["metadata"]["y"].get<double>();
        n.movable = endpointIds.count(n.id) > 0;  // Only endpoints are movable
        
        allIdToIndex[n.id] = allNodes.size();
        allNodes.push_back(n);
        
        // Also add to optimization nodes if it's an endpoint
        if (endpointIds.count(n.id) > 0) {
            idToIndex[n.id] = nodes.size();
            nodes.push_back(n);
        }
    }

    std::cout << "[OctilinearOptimizer] Loaded " << nodes.size() << " section endpoints (out of " 
              << allNodes.size() << " total nodes)" << std::endl;

    // Compute bounds from endpoints only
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

    // Load edges (for output purposes)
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

    // Load line colors
    if (j.contains("lines")) {
        for (const auto& l : j["lines"]) {
            std::string lid = l["id"].get<std::string>();
            std::string color = l.value("color", std::string("#000000"));
            lineColors[lid] = color;
        }
    }

    // Read precomputed average edge length from metadata (if available)
    d = 0.0;
    if (j.contains("metadata") && j["metadata"].contains("averageEdgeLength")) {
        d = j["metadata"]["averageEdgeLength"].get<double>();
        std::cout << "[OctilinearOptimizer] Loaded averageEdgeLength from metadata: " << d << std::endl;
    }

    solvedCoords.assign(nodes.size(), {0.0, 0.0});
    solvedDirIndex.assign(sections.size(), -1);
    
    std::cout << "[OctilinearOptimizer] Optimization variables: " << nodes.size() << " endpoints, "
              << sections.size() << " sections" << std::endl;
}

void OctilinearOptimizer::computeAverageStep() {
    // Skip if already loaded from JSON metadata
    if (d > 1e-6) {
        std::cout << "[OctilinearOptimizer] Using precomputed d = " << d << std::endl;
        return;
    }
    
    // Compute d from SECTIONS (not original edges)
    double sum = 0.0;
    int cnt = 0;
    double minLen = 1e9, maxLen = 0.0;
    
    for (const auto& sec : sections) {
        auto itS = idToIndex.find(sec.sourceId);
        auto itT = idToIndex.find(sec.targetId);
        if (itS == idToIndex.end() || itT == idToIndex.end()) continue;
        const auto& a = nodes[itS->second];
        const auto& b = nodes[itT->second];
        double dist = chebyshev(a.x0, a.y0, b.x0, b.y0);
        if (dist > 0) {
            sum += dist;
            minLen = std::min(minLen, dist);
            maxLen = std::max(maxLen, dist);
            ++cnt;
        }
    }
    d = (cnt > 0) ? sum / cnt : 1.0;
    if (d <= 1e-6) d = 1.0;
    
    std::cout << "[OctilinearOptimizer] Section lengths: min=" << minLen 
              << ", max=" << maxLen << ", avg(d)=" << d 
              << " (from " << cnt << " sections)" << std::endl;
}

void OctilinearOptimizer::buildBounds() {
    if (nodes.empty()) return;
    double pad = 20.0 * d;
    minX -= pad;
    maxX += pad;
    minY -= pad;
    maxY += pad;
}

void OctilinearOptimizer::buildNeighborMap(double radius) {
    neighborMap.assign(nodes.size(), {});
    int totalPairs = 0;
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (!nodes[i].movable) continue;
        for (size_t j = i + 1; j < nodes.size(); ++j) {
            if (!nodes[j].movable) continue;
            double dist = chebyshev(nodes[i].x0, nodes[i].y0, nodes[j].x0, nodes[j].y0);
            if (dist <= radius) {
                neighborMap[i].push_back(static_cast<int>(j));
                neighborMap[j].push_back(static_cast<int>(i));
                totalPairs++;
            }
        }
    }
    std::cout << "[OctilinearOptimizer] Neighbor pairs for spacing: " << totalPairs 
              << " (radius = " << radius << ", d = " << d << ")" << std::endl;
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

void OctilinearOptimizer::buildNodeLinesMap() {
    nodeLinesMap.clear();
    
    // For each edge, record which lines pass through each node
    for (const auto& edge : edges) {
        for (const auto& lineId : edge.lines) {
            nodeLinesMap[edge.sourceId].insert(lineId);
            nodeLinesMap[edge.targetId].insert(lineId);
        }
    }
    
    int totalNodeLines = 0;
    for (const auto& kv : nodeLinesMap) {
        totalNodeLines += static_cast<int>(kv.second.size());
    }
    std::cout << "[OctilinearOptimizer] Node-line mappings: " << nodeLinesMap.size() 
              << " nodes, avg " << (nodeLinesMap.empty() ? 0.0 : totalNodeLines / (double)nodeLinesMap.size())
              << " lines per node" << std::endl;
}

bool OctilinearOptimizer::shareLines(const std::string& nodeId, const Section& section) const {
    auto itNode = nodeLinesMap.find(nodeId);
    if (itNode == nodeLinesMap.end()) return false; // Node has no lines
    
    const auto& nodeLines = itNode->second;
    
    // Extract line ID from section.lineId (e.g., "U8" from lineId or from id "U8_sec_0")
    std::string sectionLine = section.lineId;
    if (sectionLine.empty() && !section.id.empty()) {
        // Extract from section ID (format: "U8_sec_0")
        size_t pos = section.id.find("_sec_");
        if (pos != std::string::npos) {
            sectionLine = section.id.substr(0, pos);
        }
    }
    
    // Check if the section's line is in the node's lines
    if (!sectionLine.empty() && nodeLines.count(sectionLine)) {
        return true;
    }
    
    return false;
}

std::vector<OctilinearOptimizer::NodeSectionPair> 
OctilinearOptimizer::buildPointEdgePairs(double radius) {
    std::vector<NodeSectionPair> pairs;
    
    // For each node (point)
    for (size_t ni = 0; ni < nodes.size(); ++ni) {
        const auto& node = nodes[ni];
        
        // For each section (edge)
        for (size_t si = 0; si < sections.size(); ++si) {
            const auto& sec = sections[si];
            
            // Skip if node is an endpoint of this section
            if (node.id == sec.sourceId || node.id == sec.targetId) continue;
            
            // Skip if node shares a line with this section
            if (shareLines(node.id, sec)) continue;
            
            // Get section endpoints
            auto itS = idToIndex.find(sec.sourceId);
            auto itT = idToIndex.find(sec.targetId);
            if (itS == idToIndex.end() || itT == idToIndex.end()) continue;
            
            const auto& endpointA = nodes[itS->second];
            const auto& endpointB = nodes[itT->second];
            
            // Compute approximate distance from node to section
            // Use distance to midpoint as a heuristic
            double midX = (endpointA.x0 + endpointB.x0) / 2.0;
            double midY = (endpointA.y0 + endpointB.y0) / 2.0;
            double distToMid = chebyshev(node.x0, node.y0, midX, midY);
            
            // Also check distance to both endpoints
            double distToA = chebyshev(node.x0, node.y0, endpointA.x0, endpointA.y0);
            double distToB = chebyshev(node.x0, node.y0, endpointB.x0, endpointB.y0);
            double minDist = std::min({distToMid, distToA, distToB});
            
            // Only include if within radius
            if (minDist <= radius) {
                pairs.push_back({static_cast<int>(ni), static_cast<int>(si), minDist});
            }
        }
    }
    
    std::cout << "[OctilinearOptimizer] Point-to-edge pairs within radius " << radius 
              << ": " << pairs.size() << " (out of " 
              << (nodes.size() * sections.size()) << " possible)" << std::endl;
    
    return pairs;
}

void OctilinearOptimizer::solve(const Config& cfg) {
    std::cout << "[OctilinearOptimizer] solve() starting..." << std::endl;
    std::cout << "[OctilinearOptimizer] d = " << d << ", nodes = " << nodes.size() 
              << ", sections = " << sections.size() << std::endl;
    
    // Use configured radius factor for spacing constraints
    buildNeighborMap(cfg.neighborRadiusFactor * d);
    buildIncidents();
    buildNodeLinesMap();

    std::cout << "[OctilinearOptimizer] Creating Gurobi environment..." << std::endl;
    
    GRBEnv env = GRBEnv(true);
    env.set(GRB_IntParam_OutputFlag, 1);
    env.set(GRB_IntParam_Threads, 1);  // Use single thread for stability
    env.start();

    std::cout << "[OctilinearOptimizer] Creating model..." << std::endl;
    
    GRBModel model(env);
    model.set(GRB_StringAttr_ModelName, "octilinear_optimizer");
    model.set(GRB_DoubleParam_TimeLimit, cfg.timeLimitSec);
    model.set(GRB_DoubleParam_MIPGap, cfg.mipGap);

    if (cfg.logToFile) {
        try {
            // Use input file's directory to determine output location
            std::filesystem::path inputDir = std::filesystem::path(inputPath).parent_path();
            std::filesystem::path logPath = inputDir / "octilinear.log";
            std::filesystem::create_directories(inputDir);
            // Clear the log file before writing (overwrite instead of append)
            std::ofstream clearLog(logPath.string(), std::ios::trunc);
            clearLog.close();
            model.set(GRB_StringParam_LogFile, logPath.string());
            std::cout << "[OctilinearOptimizer] Log file: " << logPath.string() << std::endl;
        } catch (...) {
        }
    }

    // Build set of directly connected node pairs (by sections)
    std::set<std::pair<int, int>> connectedPairs;
    for (const auto& sec : sections) {
        auto itS = idToIndex.find(sec.sourceId);
        auto itT = idToIndex.find(sec.targetId);
        if (itS != idToIndex.end() && itT != idToIndex.end()) {
            int sIdx = static_cast<int>(itS->second);
            int tIdx = static_cast<int>(itT->second);
            connectedPairs.insert({std::min(sIdx, tIdx), std::max(sIdx, tIdx)});
        }
    }
    std::cout << "[OctilinearOptimizer] Connected node pairs: " << connectedPairs.size() << std::endl;

    const int dirNum = 8;
    // eps: relative tolerance for direction constraints (1% of d)
    const double eps = 0.01 * d;
    // M: Big-M must be larger than max possible coordinate difference
    const double M = 2.0 * std::max(maxX - minX, maxY - minY);
    std::cout << "[OctilinearOptimizer] eps=" << eps << ", M=" << M << std::endl;

    std::vector<GRBVar> xVar(nodes.size());
    std::vector<GRBVar> yVar(nodes.size());

    std::cout << "***********************************" << std::endl;
    std::cout << nodes.size() << " nodes to optimize." << std::endl;
    std::cout << "***********************************" << std::endl;
    std::cout << d << " average edge length." << std::endl;
    std::cout << "***********************************" << std::endl;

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

    // Direction variables with ORIGINAL DIRECTION PREFERENCE
    // For each section, compute original direction and penalize deviation from it
    // This reduces unnecessary bends by encouraging directions close to the original
    std::vector<std::array<GRBVar, dirNum>> dirVar(sections.size());
    // Weight calculation:
    // Total displacement penalty ~ 0.05-0.1 for all nodes
    // 109 sections, if each deviates by 1 step (45°), we want this to cost ~0.02
    // So: 0.02 = weight * 1 * 109, weight ≈ 0.0002
    // For 2 steps (90°): cost = 0.0002 * 4 * 109 = 0.087 (very significant)
    // This should strongly discourage 90° deviations
    double directionPenaltyWeight = 0.001;  // Per section, per (angle_diff/45)^2
    
    // Direction angles in degrees for each direction index (counter-clockwise from East)
    // 0=E(0°), 1=NE(45°), 2=N(90°), 3=NW(135°), 4=W(180°), 5=SW(225°), 6=S(270°), 7=SE(315°)
    const double dirAnglesDeg[8] = {0, 45, 90, 135, 180, 225, 270, 315};
    
    for (size_t si = 0; si < sections.size(); ++si) {
        auto itS = idToIndex.find(sections[si].sourceId);
        auto itT = idToIndex.find(sections[si].targetId);
        
        // Compute original direction angle in degrees
        double origAngleDeg = 0.0;
        if (itS != idToIndex.end() && itT != idToIndex.end()) {
            int sIdx = static_cast<int>(itS->second);
            int tIdx = static_cast<int>(itT->second);
            double dx = nodes[tIdx].x0 - nodes[sIdx].x0;
            double dy = nodes[tIdx].y0 - nodes[sIdx].y0;
            double origAngleRad = std::atan2(dy, dx);  // Range: [-pi, pi]
            origAngleDeg = origAngleRad * 180.0 / kPi();  // Range: [-180, 180]
            if (origAngleDeg < 0) origAngleDeg += 360.0;  // Range: [0, 360)
        }
        
        for (int k = 0; k < dirNum; ++k) {
            // Compute angular distance in degrees
            double angleDiff = std::abs(origAngleDeg - dirAnglesDeg[k]);
            if (angleDiff > 180.0) angleDiff = 360.0 - angleDiff;  // Wrap around
            
            // Convert to "direction steps" (each step = 45°)
            double dirSteps = angleDiff / 45.0;  // 0, 1, 2, 3, 4 (max)
            
            // Penalty increases with angular distance
            // 0 steps (same direction): 0
            // 1 step (45° off): weight * 1
            // 2 steps (90° off): weight * 4
            // 4 steps (180° off): weight * 16
            double penalty = directionPenaltyWeight * dirSteps * dirSteps;
            
            dirVar[si][k] = model.addVar(0.0, 1.0, penalty, GRB_BINARY, 
                "dir_" + std::to_string(si) + "_" + std::to_string(k));
        }
    }
    
    std::cout << "[OctilinearOptimizer] Direction preference penalty weight: " 
              << directionPenaltyWeight << std::endl;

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

        // Direction constraints using Big-M formulation (counter-clockwise from East)
        // When dirVar[si][k] = 1, constraints are enforced; when 0, they are relaxed by M
        
        // Sector 0: East (0°): dx > 0, dy = 0
        model.addConstr(dx >= eps - M * (1 - dirVar[si][0]), "dir0_dx_" + std::to_string(si));
        model.addConstr(dy <= eps + M * (1 - dirVar[si][0]), "dir0_dyU_" + std::to_string(si));
        model.addConstr(dy >= -eps - M * (1 - dirVar[si][0]), "dir0_dyL_" + std::to_string(si));

        // Sector 1: NE (45°): dx > 0, dy > 0, dx = dy
        model.addConstr(dx >= eps - M * (1 - dirVar[si][1]), "dir1_dx_" + std::to_string(si));
        model.addConstr(dy >= eps - M * (1 - dirVar[si][1]), "dir1_dy_" + std::to_string(si));
        model.addConstr(dx - dy <= eps + M * (1 - dirVar[si][1]), "dir1_eqU_" + std::to_string(si));
        model.addConstr(dx - dy >= -eps - M * (1 - dirVar[si][1]), "dir1_eqL_" + std::to_string(si));

        // Sector 2: North (90°): dx = 0, dy > 0
        model.addConstr(dy >= eps - M * (1 - dirVar[si][2]), "dir2_dy_" + std::to_string(si));
        model.addConstr(dx <= eps + M * (1 - dirVar[si][2]), "dir2_dxU_" + std::to_string(si));
        model.addConstr(dx >= -eps - M * (1 - dirVar[si][2]), "dir2_dxL_" + std::to_string(si));

        // Sector 3: NW (135°): dx < 0, dy > 0, -dx = dy
        model.addConstr(dx <= -eps + M * (1 - dirVar[si][3]), "dir3_dx_" + std::to_string(si));
        model.addConstr(dy >= eps - M * (1 - dirVar[si][3]), "dir3_dy_" + std::to_string(si));
        model.addConstr(dx + dy <= eps + M * (1 - dirVar[si][3]), "dir3_eqU_" + std::to_string(si));
        model.addConstr(dx + dy >= -eps - M * (1 - dirVar[si][3]), "dir3_eqL_" + std::to_string(si));

        // Sector 4: West (180°): dx < 0, dy = 0
        model.addConstr(dx <= -eps + M * (1 - dirVar[si][4]), "dir4_dx_" + std::to_string(si));
        model.addConstr(dy <= eps + M * (1 - dirVar[si][4]), "dir4_dyU_" + std::to_string(si));
        model.addConstr(dy >= -eps - M * (1 - dirVar[si][4]), "dir4_dyL_" + std::to_string(si));

        // Sector 5: SW (225°): dx < 0, dy < 0, dx = dy
        model.addConstr(dx <= -eps + M * (1 - dirVar[si][5]), "dir5_dx_" + std::to_string(si));
        model.addConstr(dy <= -eps + M * (1 - dirVar[si][5]), "dir5_dy_" + std::to_string(si));
        model.addConstr(dx - dy <= eps + M * (1 - dirVar[si][5]), "dir5_eqU_" + std::to_string(si));
        model.addConstr(dx - dy >= -eps - M * (1 - dirVar[si][5]), "dir5_eqL_" + std::to_string(si));

        // Sector 6: South (270°): dx = 0, dy < 0
        model.addConstr(dy <= -eps + M * (1 - dirVar[si][6]), "dir6_dy_" + std::to_string(si));
        model.addConstr(dx <= eps + M * (1 - dirVar[si][6]), "dir6_dxU_" + std::to_string(si));
        model.addConstr(dx >= -eps - M * (1 - dirVar[si][6]), "dir6_dxL_" + std::to_string(si));

        // Sector 7: SE (315°): dx > 0, dy < 0, dx = -dy
        model.addConstr(dx >= eps - M * (1 - dirVar[si][7]), "dir7_dx_" + std::to_string(si));
        model.addConstr(dy <= -eps + M * (1 - dirVar[si][7]), "dir7_dy_" + std::to_string(si));
        model.addConstr(dx + dy <= eps + M * (1 - dirVar[si][7]), "dir7_eqU_" + std::to_string(si));
        model.addConstr(dx + dy >= -eps - M * (1 - dirVar[si][7]), "dir7_eqL_" + std::to_string(si));
    }

    // Minimum edge length constraint for directly connected nodes (sections)
    // Use DIRECTIONAL HARD constraint based on initial geometry
    // This avoids Big-M and GenConstrMax which cause LP relaxation issues
    if (cfg.enableMinEdgeLength) {
        double minEdgeLen = cfg.minEdgeLengthFactor * d;
        int edgeLenX = 0, edgeLenY = 0;
        
        for (const auto& sec : sections) {
            auto itS = idToIndex.find(sec.sourceId);
            auto itT = idToIndex.find(sec.targetId);
            if (itS == idToIndex.end() || itT == idToIndex.end()) continue;
            int sIdx = static_cast<int>(itS->second);
            int tIdx = static_cast<int>(itT->second);
            std::string suffix = std::to_string(sIdx) + "_" + std::to_string(tIdx);
            
            // Calculate initial distances
            double dx0 = nodes[tIdx].x0 - nodes[sIdx].x0;
            double dy0 = nodes[tIdx].y0 - nodes[sIdx].y0;
            double absDx0 = std::abs(dx0);
            double absDy0 = std::abs(dy0);
            
            // For connected edges, we enforce in the dominant direction
            if (absDx0 >= absDy0) {
                // X is dominant direction
                if (dx0 >= 0) {
                    model.addConstr(xVar[tIdx] - xVar[sIdx] >= minEdgeLen, "edgeLenXpos_" + suffix);
                } else {
                    model.addConstr(xVar[sIdx] - xVar[tIdx] >= minEdgeLen, "edgeLenXneg_" + suffix);
                }
                edgeLenX++;
            } else {
                // Y is dominant direction
                if (dy0 >= 0) {
                    model.addConstr(yVar[tIdx] - yVar[sIdx] >= minEdgeLen, "edgeLenYpos_" + suffix);
                } else {
                    model.addConstr(yVar[sIdx] - yVar[tIdx] >= minEdgeLen, "edgeLenYneg_" + suffix);
                }
                edgeLenY++;
            }
        }
        std::cout << "[OctilinearOptimizer] Min edge length DIRECTIONAL HARD constraints: " 
                  << (edgeLenX + edgeLenY) << " sections (X: " << edgeLenX << ", Y: " << edgeLenY 
                  << ", target >= " << minEdgeLen << ")" << std::endl;
    }

    // Minimum spacing for non-adjacent nodes using DIRECTIONAL HARD constraints
    // Key insight: For L∞ distance, we need |dx| >= s OR |dy| >= s (disjunction)
    // To avoid Big-M, we choose the direction based on initial geometry:
    // - If nodes are initially more separated in X, enforce |dx| >= s
    // - If nodes are initially more separated in Y, enforce |dy| >= s
    // This is a LINEAR constraint without binary variables!
    if (cfg.enableSpacing) {
        double minSpacing = cfg.minSpacingFactor * d;
        int spacingPairsX = 0;
        int spacingPairsY = 0;
        int skippedFarPairs = 0;
        
        // Threshold: only add constraints for pairs initially within 4x minSpacing
        // Increased from 2x to catch more potential overlaps (e.g., parallel lines)
        double initialThreshold = 6.0 * minSpacing;
        
        // Iterate over ALL pairs of movable nodes
        for (size_t i = 0; i < nodes.size(); ++i) {
            if (!nodes[i].movable) continue;
            for (size_t j = i + 1; j < nodes.size(); ++j) {
                if (!nodes[j].movable) continue;
                
                // Skip pairs that are directly connected by a section
                auto pair = std::make_pair(static_cast<int>(i), static_cast<int>(j));
                if (connectedPairs.count(pair)) continue;
                
                // Calculate initial distances
                double dx0 = nodes[i].x0 - nodes[j].x0;
                double dy0 = nodes[i].y0 - nodes[j].y0;
                double absDx0 = std::abs(dx0);
                double absDy0 = std::abs(dy0);
                double initialChebyshev = std::max(absDx0, absDy0);
                
                // Skip pairs that are already far apart (> 2x minSpacing in Chebyshev)
                // These are unlikely to become too close
                if (initialChebyshev > initialThreshold) {
                    skippedFarPairs++;
                    continue;
                }
                
                std::string suffix = std::to_string(i) + "_" + std::to_string(j);
                
                // Choose constraint direction based on initial geometry
                // Key insight: choose the axis where nodes are MORE separated
                // This reduces the constraint's impact on the solution
                // Also add a small threshold to avoid forcing separation in nearly-equal directions
                double ratio = (absDy0 > 1e-9) ? absDx0 / absDy0 : 1000.0;
                
                // If ratio > 1.2, X is clearly the dominant direction
                // If ratio < 0.83 (1/1.2), Y is clearly the dominant direction
                // Otherwise, choose based on which already satisfies the constraint
                bool useXDirection;
                if (ratio > 1.2) {
                    useXDirection = true;
                } else if (ratio < 0.83) {
                    useXDirection = false;
                } else {
                    // Nearly equal - prefer the one that already satisfies or is closer to satisfying
                    useXDirection = (absDx0 >= absDy0);
                }
                
                if (useXDirection) {
                    // X direction is the natural separation axis
                    if (dx0 >= 0) {
                        model.addConstr(xVar[i] - xVar[j] >= minSpacing, "spXpos_" + suffix);
                    } else {
                        model.addConstr(xVar[j] - xVar[i] >= minSpacing, "spXneg_" + suffix);
                    }
                    spacingPairsX++;
                } else {
                    // Y direction is the natural separation axis
                    if (dy0 >= 0) {
                        model.addConstr(yVar[i] - yVar[j] >= minSpacing, "spYpos_" + suffix);
                    } else {
                        model.addConstr(yVar[j] - yVar[i] >= minSpacing, "spYneg_" + suffix);
                    }
                    spacingPairsY++;
                }
            }
        }
        std::cout << "[OctilinearOptimizer] Spacing DIRECTIONAL HARD constraints: " 
                  << (spacingPairsX + spacingPairsY) << " pairs "
                  << "(X-dir: " << spacingPairsX << ", Y-dir: " << spacingPairsY << ")" << std::endl;
        std::cout << "[OctilinearOptimizer] Skipped " << skippedFarPairs 
                  << " pairs (initial distance > " << initialThreshold << ")" << std::endl;
        std::cout << "[OctilinearOptimizer] minSpacing = " << minSpacing << std::endl;
    }

    // Point-to-edge distance constraint: nodes cannot be on/near edges of other lines
    // For octilinear edges, compute perpendicular distance based on edge direction
    if (cfg.enablePointToEdgeDistance) {
        double minDist = cfg.minPointToEdgeDistFactor * d;
        auto pairs = buildPointEdgePairs(cfg.pointToEdgeRadiusFactor * d);
        
        int constraintCount = 0;
        for (const auto& pair : pairs) {
            int ni = pair.nodeIdx;
            int si = pair.sectionIdx;
            
            const auto& sec = sections[si];
            auto itS = idToIndex.find(sec.sourceId);
            auto itT = idToIndex.find(sec.targetId);
            if (itS == idToIndex.end() || itT == idToIndex.end()) continue;
            
            int sIdx = static_cast<int>(itS->second);
            int tIdx = static_cast<int>(itT->second);
            std::string suffix = std::to_string(ni) + "_" + std::to_string(si);
            
            // For each of the 8 possible directions the edge could take,
            // enforce minimum perpendicular distance when that direction is active
            // New order: 0=E, 1=NE, 2=N, 3=NW, 4=W, 5=SW, 6=S, 7=SE
            
            // Horizontal edges (0=East, 4=West): perpendicular distance is |dy|
            GRBVar dy_pos = model.addVar(0, GRB_INFINITY, 0, GRB_CONTINUOUS, "p2e_dyp_" + suffix);
            GRBVar dy_neg = model.addVar(0, GRB_INFINITY, 0, GRB_CONTINUOUS, "p2e_dyn_" + suffix);
            model.addConstr(dy_pos >= yVar[ni] - yVar[sIdx], "p2e_dyp1_" + suffix);
            model.addConstr(dy_pos >= yVar[ni] - yVar[tIdx], "p2e_dyp2_" + suffix);
            model.addConstr(dy_neg >= yVar[sIdx] - yVar[ni], "p2e_dyn1_" + suffix);
            model.addConstr(dy_neg >= yVar[tIdx] - yVar[ni], "p2e_dyn2_" + suffix);
            model.addConstr(dy_pos + dy_neg >= minDist * dirVar[si][0], "p2e_dir0_" + suffix);  // East
            model.addConstr(dy_pos + dy_neg >= minDist * dirVar[si][4], "p2e_dir4_" + suffix);  // West
            
            // Vertical edges (2=North, 6=South): perpendicular distance is |dx|
            GRBVar dx_pos = model.addVar(0, GRB_INFINITY, 0, GRB_CONTINUOUS, "p2e_dxp_" + suffix);
            GRBVar dx_neg = model.addVar(0, GRB_INFINITY, 0, GRB_CONTINUOUS, "p2e_dxn_" + suffix);
            model.addConstr(dx_pos >= xVar[ni] - xVar[sIdx], "p2e_dxp1_" + suffix);
            model.addConstr(dx_pos >= xVar[ni] - xVar[tIdx], "p2e_dxp2_" + suffix);
            model.addConstr(dx_neg >= xVar[sIdx] - xVar[ni], "p2e_dxn1_" + suffix);
            model.addConstr(dx_neg >= xVar[tIdx] - xVar[ni], "p2e_dxn2_" + suffix);
            model.addConstr(dx_pos + dx_neg >= minDist * dirVar[si][2], "p2e_dir2_" + suffix);  // North
            model.addConstr(dx_pos + dx_neg >= minDist * dirVar[si][6], "p2e_dir6_" + suffix);  // South
            
            // Diagonal edges (1=NE, 5=SW): dx=dy direction, perpendicular is |dx-dy|/sqrt(2)
            GRBVar d_ne_pos = model.addVar(0, GRB_INFINITY, 0, GRB_CONTINUOUS, "p2e_dnep_" + suffix);
            GRBVar d_ne_neg = model.addVar(0, GRB_INFINITY, 0, GRB_CONTINUOUS, "p2e_dnen_" + suffix);
            GRBLinExpr diff_ne_a = (xVar[ni] - yVar[ni]) - (xVar[sIdx] - yVar[sIdx]);
            GRBLinExpr diff_ne_b = (xVar[ni] - yVar[ni]) - (xVar[tIdx] - yVar[tIdx]);
            model.addConstr(d_ne_pos >= diff_ne_a, "p2e_dnep1_" + suffix);
            model.addConstr(d_ne_pos >= diff_ne_b, "p2e_dnep2_" + suffix);
            model.addConstr(d_ne_neg >= -diff_ne_a, "p2e_dnen1_" + suffix);
            model.addConstr(d_ne_neg >= -diff_ne_b, "p2e_dnen2_" + suffix);
            model.addConstr(d_ne_pos + d_ne_neg >= minDist * 1.414 * dirVar[si][1], "p2e_dir1_" + suffix);  // NE
            model.addConstr(d_ne_pos + d_ne_neg >= minDist * 1.414 * dirVar[si][5], "p2e_dir5_" + suffix);  // SW
            
            // Diagonal edges (3=NW, 7=SE): dx=-dy direction, perpendicular is |dx+dy|/sqrt(2)
            GRBVar d_nw_pos = model.addVar(0, GRB_INFINITY, 0, GRB_CONTINUOUS, "p2e_dnwp_" + suffix);
            GRBVar d_nw_neg = model.addVar(0, GRB_INFINITY, 0, GRB_CONTINUOUS, "p2e_dnwn_" + suffix);
            GRBLinExpr sum_nw_a = (xVar[ni] + yVar[ni]) - (xVar[sIdx] + yVar[sIdx]);
            GRBLinExpr sum_nw_b = (xVar[ni] + yVar[ni]) - (xVar[tIdx] + yVar[tIdx]);
            model.addConstr(d_nw_pos >= sum_nw_a, "p2e_dnwp1_" + suffix);
            model.addConstr(d_nw_pos >= sum_nw_b, "p2e_dnwp2_" + suffix);
            model.addConstr(d_nw_neg >= -sum_nw_a, "p2e_dnwn1_" + suffix);
            model.addConstr(d_nw_neg >= -sum_nw_b, "p2e_dnwn2_" + suffix);
            model.addConstr(d_nw_pos + d_nw_neg >= minDist * 1.414 * dirVar[si][3], "p2e_dir3_" + suffix);  // NW
            model.addConstr(d_nw_pos + d_nw_neg >= minDist * 1.414 * dirVar[si][7], "p2e_dir7_" + suffix);  // SE
            
            constraintCount++;
        }
        
        std::cout << "[OctilinearOptimizer] Point-to-edge distance constraints: " << constraintCount 
                  << " point-section pairs (min distance = " << minDist << ")" << std::endl;
    }

    // Direction separation: at each node, different edges must use different directions
    // Exception: sections sharing the same two endpoints (shared-line sections like U1 and U3)
    // are allowed to have the same direction since they represent the same physical edge.
    {
        // Build set of same-endpoint section groups (shared lines)
        // Key: sorted(sourceID, targetID), Value: list of section indices
        std::map<std::pair<std::string, std::string>, std::vector<int>> sameEdgeSections;
        for (size_t si = 0; si < sections.size(); ++si) {
            std::string a = std::min(sections[si].sourceId, sections[si].targetId);
            std::string b = std::max(sections[si].sourceId, sections[si].targetId);
            sameEdgeSections[{a, b}].push_back(static_cast<int>(si));
        }
        
        int separationCount = 0;
        
        for (size_t vi = 0; vi < incidents.size(); ++vi) {
            const auto& incs = incidents[vi];
            if (incs.size() < 2) continue;
            
            // For each pair of incident edges at this node
            for (size_t p = 0; p < incs.size(); ++p) {
                for (size_t q = p + 1; q < incs.size(); ++q) {
                    int secP = incs[p].sectionIdx;
                    int secQ = incs[q].sectionIdx;
                    
                    // Check if these two sections share the same endpoints (shared-line case)
                    std::string aP = std::min(sections[secP].sourceId, sections[secP].targetId);
                    std::string bP = std::max(sections[secP].sourceId, sections[secP].targetId);
                    std::string aQ = std::min(sections[secQ].sourceId, sections[secQ].targetId);
                    std::string bQ = std::max(sections[secQ].sourceId, sections[secQ].targetId);
                    
                    if (aP == aQ && bP == bQ) {
                        // Same physical edge (shared lines) - skip, same direction is fine
                        continue;
                    }
                    
                    // Different edges: outgoing directions from this node must differ
                    // If section is sourced at this node, direction k is outgoing direction
                    // If section targets this node, outgoing direction is (k+4)%8 (flipped)
                    bool pAsSource = incs[p].asSource;
                    bool qAsSource = incs[q].asSource;
                    
                    for (int k = 0; k < dirNum; ++k) {
                        // Map direction k to outgoing direction from this node
                        int outDirP = pAsSource ? k : (k + 4) % dirNum;
                        
                        // Find which direction index for section Q gives the same outgoing direction
                        int outDirQ_needed = outDirP;  // same outgoing direction
                        int kQ = qAsSource ? outDirQ_needed : (outDirQ_needed + 4) % dirNum;
                        
                        // Forbid: dirVar[secP][k] + dirVar[secQ][kQ] <= 1
                        std::string suffix = std::to_string(vi) + "_" + 
                                            std::to_string(secP) + "_" + std::to_string(secQ) + 
                                            "_k" + std::to_string(k);
                        model.addConstr(dirVar[secP][k] + dirVar[secQ][kQ] <= 1, 
                                       "dirSep_" + suffix);
                    }
                    separationCount++;
                }
            }
        }
        
        std::cout << "[OctilinearOptimizer] Direction separation constraints: " << separationCount 
                  << " edge pairs at junctions (8 constraints each)" << std::endl;
    }

    GRBQuadExpr obj = 0;
    
    // Primary objective: minimize displacement from original positions
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (!nodes[i].movable) continue;
        obj += (xVar[i] - nodes[i].x0) * (xVar[i] - nodes[i].x0);
        obj += (yVar[i] - nodes[i].y0) * (yVar[i] - nodes[i].y0);
    }
    
    // Soft constraint: penalize edges that deviate from target length
    // This encourages uniform edge lengths (both too short AND too long are penalized)
    if (cfg.edgeLengthPenaltyWeight > 0) {
        double targetLen = cfg.minEdgeLengthFactor * d;
        double maxDesiredLen = 2.0 * d;  // Penalize edges longer than 2x average
        int softEdgeCount = 0;
        
        for (const auto& sec : sections) {
            auto itS = idToIndex.find(sec.sourceId);
            auto itT = idToIndex.find(sec.targetId);
            if (itS == idToIndex.end() || itT == idToIndex.end()) continue;
            int sIdx = static_cast<int>(itS->second);
            int tIdx = static_cast<int>(itT->second);
            std::string suffix = std::to_string(sIdx) + "_" + std::to_string(tIdx);
            
            // Auxiliary variable: shortage = max(0, targetLen - actualLength)
            // We need to approximate max(|dx|, |dy|) for Chebyshev distance
            // Use auxiliary variables for absolute values
            GRBVar axSoft = model.addVar(0, GRB_INFINITY, 0, GRB_CONTINUOUS, "softAx_" + suffix);
            GRBVar aySoft = model.addVar(0, GRB_INFINITY, 0, GRB_CONTINUOUS, "softAy_" + suffix);
            
            model.addConstr(axSoft >= xVar[sIdx] - xVar[tIdx], "softAxP_" + suffix);
            model.addConstr(axSoft >= xVar[tIdx] - xVar[sIdx], "softAxN_" + suffix);
            model.addConstr(aySoft >= yVar[sIdx] - yVar[tIdx], "softAyP_" + suffix);
            model.addConstr(aySoft >= yVar[tIdx] - yVar[sIdx], "softAyN_" + suffix);
            
            // maxDist approximates max(|dx|, |dy|) - we use max of two variables
            GRBVar maxDist = model.addVar(0, GRB_INFINITY, 0, GRB_CONTINUOUS, "maxDist_" + suffix);
            model.addConstr(maxDist >= axSoft, "maxDistX_" + suffix);
            model.addConstr(maxDist >= aySoft, "maxDistY_" + suffix);
            
            // shortage = max(0, targetLen - maxDist) for too-short edges
            GRBVar shortage = model.addVar(0, GRB_INFINITY, 0, GRB_CONTINUOUS, "shortage_" + suffix);
            model.addConstr(shortage >= targetLen - maxDist, "shortageCalc_" + suffix);
            
            // excess = max(0, maxDist - maxDesiredLen) for too-long edges
            GRBVar excess = model.addVar(0, GRB_INFINITY, 0, GRB_CONTINUOUS, "excess_" + suffix);
            model.addConstr(excess >= maxDist - maxDesiredLen, "excessCalc_" + suffix);
            
            // Add squared penalty to objective (quadratic penalty is smoother)
            // Penalize short edges more heavily than long edges
            obj += cfg.edgeLengthPenaltyWeight * shortage * shortage;
            obj += cfg.edgeLengthPenaltyWeight * 0.5 * excess * excess;  // Lower weight for long edges
            softEdgeCount++;
        }
        
        std::cout << "[OctilinearOptimizer] Soft edge length penalty: " << softEdgeCount 
                  << " sections (weight = " << cfg.edgeLengthPenaltyWeight 
                  << ", target = " << targetLen << ", max = " << maxDesiredLen << ")" << std::endl;
    }
    
    // Turn smoothness constraint: preserve original turn angles at junctions
    // For consecutive edges on the SAME LINE, enforce that the turn angle 
    // matches the original (discretized to 45° steps)
    // This prevents a 45° bend from becoming a 315° bend
    {
        int turnConstraintCount = 0;
        
        // For each node with exactly 2 incident edges from the same line,
        // constrain their relative directions to match original turn angle
        for (size_t vi = 0; vi < incidents.size(); ++vi) {
            const auto& incs = incidents[vi];
            if (incs.size() != 2) continue;  // Only degree-2 nodes (pass-through)
            
            // Check if both edges are from the same line (consecutive edges)
            int secP = incs[0].sectionIdx;
            int secQ = incs[1].sectionIdx;
            
            // Extract line IDs
            std::string lineP = sections[secP].lineId;
            std::string lineQ = sections[secQ].lineId;
            if (lineP.empty()) {
                size_t pos = sections[secP].id.find("_sec_");
                if (pos != std::string::npos) lineP = sections[secP].id.substr(0, pos);
            }
            if (lineQ.empty()) {
                size_t pos = sections[secQ].id.find("_sec_");
                if (pos != std::string::npos) lineQ = sections[secQ].id.substr(0, pos);
            }
            
            // Only constrain if same line (consecutive sections)
            if (lineP != lineQ || lineP.empty()) continue;
            
            bool pAsSource = incs[0].asSource;
            bool qAsSource = incs[1].asSource;
            
            // Calculate original turn angle in direction steps
            double origAngleP = incs[0].angle;
            double origAngleQ = incs[1].angle;
            double origTurnAngle = std::abs(origAngleP - origAngleQ);
            if (origTurnAngle > kPi()) origTurnAngle = 2 * kPi() - origTurnAngle;
            int origTurnSteps = static_cast<int>(std::round(origTurnAngle / (kPi() / 4)));
            if (origTurnSteps > 4) origTurnSteps = 4;
            
            // For each direction choice of edge P, constrain edge Q's direction
            // to maintain the original turn angle (or close to it)
            std::string suffix = std::to_string(vi) + "_" + std::to_string(secP) + "_" + std::to_string(secQ);
            
            for (int kP = 0; kP < dirNum; ++kP) {
                // Outgoing direction from node for edge P
                int outDirP = pAsSource ? kP : (kP + 4) % dirNum;
                
                // Calculate which directions for Q would preserve the turn angle
                // The allowed Q directions should give |outDirP - outDirQ| ≈ origTurnSteps
                for (int kQ = 0; kQ < dirNum; ++kQ) {
                    int outDirQ = qAsSource ? kQ : (kQ + 4) % dirNum;
                    
                    int newTurnSteps = std::abs(outDirP - outDirQ);
                    if (newTurnSteps > 4) newTurnSteps = 8 - newTurnSteps;
                    
                    int deviation = std::abs(newTurnSteps - origTurnSteps);
                    
                    // Forbid combinations that change turn angle by more than 1 step (45°)
                    // This is a HARD constraint: if dirP[kP]=1, then forbid bad kQ choices
                    if (deviation > 1) {
                        // If P chooses kP AND Q chooses kQ, that's forbidden
                        // dirP[kP] + dirQ[kQ] <= 1
                        model.addConstr(dirVar[secP][kP] + dirVar[secQ][kQ] <= 1,
                            "turnForbid_" + suffix + "_" + std::to_string(kP) + "_" + std::to_string(kQ));
                        turnConstraintCount++;
                    }
                }
            }
        }
        
        std::cout << "[OctilinearOptimizer] Turn angle preservation constraints: " << turnConstraintCount 
                  << " forbidden direction pairs" << std::endl;
    }
    
    model.setObjective(obj, GRB_MINIMIZE);

    std::cout << "[OctilinearOptimizer] Starting optimization..." << std::endl;
    std::cout << "[OctilinearOptimizer] Model: " << model.get(GRB_IntAttr_NumConstrs) << " constraints, "
              << model.get(GRB_IntAttr_NumVars) << " variables" << std::endl;
    
    model.optimize();

    std::cout << "[OctilinearOptimizer] Optimization finished." << std::endl;
    
    int status = model.get(GRB_IntAttr_Status);
    int solCount = model.get(GRB_IntAttr_SolCount);
    
    std::cout << "[OctilinearOptimizer] Status: " << status << ", SolCount: " << solCount << std::endl;
    
    if (solCount == 0) {
        throw std::runtime_error("No feasible solution found, status=" + std::to_string(status));
    }
    
    // Accept any solution we have (even if not proven optimal)
    if (status != GRB_OPTIMAL && status != GRB_SUBOPTIMAL && status != GRB_TIME_LIMIT) {
        std::cout << "[OctilinearOptimizer] Warning: Unexpected status " << status 
                  << ", but using available solution." << std::endl;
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
    
    // Calculate and report objective function components
    std::cout << "\n========================================" << std::endl;
    std::cout << "Objective Function Analysis" << std::endl;
    std::cout << "========================================" << std::endl;
    
    // Part 1: Displacement penalty (sum of squared distances from original positions)
    double displacementPenalty = 0.0;
    double maxDisplacement = 0.0;
    int movedNodes = 0;
    
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (!nodes[i].movable) continue;
        double dx = solvedCoords[i].first - nodes[i].x0;
        double dy = solvedCoords[i].second - nodes[i].y0;
        double dist = std::sqrt(dx * dx + dy * dy);
        double penalty = dx * dx + dy * dy;
        displacementPenalty += penalty;
        maxDisplacement = std::max(maxDisplacement, dist);
        if (dist > 1e-6) movedNodes++;
    }
    
    std::cout << "Part 1: Displacement Penalty" << std::endl;
    std::cout << "   Total penalty: " << displacementPenalty << std::endl;
    std::cout << "   Moved nodes: " << movedNodes << " / " << nodes.size() << std::endl;
    std::cout << "   Avg displacement: " << (movedNodes > 0 ? std::sqrt(displacementPenalty / movedNodes) : 0.0) << std::endl;
    std::cout << "   Max displacement: " << maxDisplacement << std::endl;
    
    // Part 2: Edge length soft penalty
    double edgeLengthPenalty = 0.0;
    int shortEdges = 0;
    double minEdgeLen = 0.0;
    double avgEdgeLen = 0.0;
    
    if (cfg.edgeLengthPenaltyWeight > 0) {
        double targetLen = cfg.minEdgeLengthFactor * d;
        
        for (const auto& sec : sections) {
            auto itS = idToIndex.find(sec.sourceId);
            auto itT = idToIndex.find(sec.targetId);
            if (itS == idToIndex.end() || itT == idToIndex.end()) continue;
            
            int sIdx = static_cast<int>(itS->second);
            int tIdx = static_cast<int>(itT->second);
            
            double dx = solvedCoords[tIdx].first - solvedCoords[sIdx].first;
            double dy = solvedCoords[tIdx].second - solvedCoords[sIdx].second;
            double edgeLen = chebyshev(solvedCoords[sIdx].first, solvedCoords[sIdx].second,
                                       solvedCoords[tIdx].first, solvedCoords[tIdx].second);
            
            avgEdgeLen += edgeLen;
            if (minEdgeLen == 0.0 || edgeLen < minEdgeLen) {
                minEdgeLen = edgeLen;
            }
            
            if (edgeLen < targetLen) {
                double shortage = targetLen - edgeLen;
                edgeLengthPenalty += shortage * shortage;
                shortEdges++;
            }
        }
        
        avgEdgeLen /= sections.size();
        edgeLengthPenalty *= cfg.edgeLengthPenaltyWeight;
        
        std::cout << "\nPart 2: Edge Length Soft Penalty" << std::endl;
        std::cout << "   Total penalty (unweighted): " << edgeLengthPenalty / cfg.edgeLengthPenaltyWeight << std::endl;
        std::cout << "   Total penalty (weighted): " << edgeLengthPenalty << std::endl;
        std::cout << "   Weight coefficient: " << cfg.edgeLengthPenaltyWeight << std::endl;
        std::cout << "   Target edge length: " << targetLen << " (= " << cfg.minEdgeLengthFactor << " * d)" << std::endl;
        std::cout << "   Short edges count: " << shortEdges << " / " << sections.size() << std::endl;
        std::cout << "   Min edge length: " << minEdgeLen << " (" << (minEdgeLen/d) << " * d)" << std::endl;
        std::cout << "   Avg edge length: " << avgEdgeLen << " (" << (avgEdgeLen/d) << " * d)" << std::endl;
    } else {
        std::cout << "\nPart 2: Edge Length Soft Penalty - DISABLED" << std::endl;
    }
    
    // Total objective
    double totalObjective = displacementPenalty + edgeLengthPenalty;
    double objFromGurobi = model.get(GRB_DoubleAttr_ObjVal);
    
    std::cout << "\nTotal Objective Function:" << std::endl;
    std::cout << "   Calculated: " << totalObjective << std::endl;
    std::cout << "   Gurobi reported: " << objFromGurobi << std::endl;
    std::cout << "   Composition: Displacement " << (displacementPenalty / totalObjective * 100) 
              << "%, Edge penalty " << (edgeLengthPenalty / totalObjective * 100) << "%" << std::endl;
    
    std::cout << "\nWeight Tuning Recommendations:" << std::endl;
    if (edgeLengthPenalty / totalObjective < 0.01 && shortEdges > 0) {
        std::cout << "   Edge penalty too small (<1%), increase edgeLengthPenaltyWeight" << std::endl;
        std::cout << "   Recommended: " << cfg.edgeLengthPenaltyWeight * 10 << " (10x current)" << std::endl;
    } else if (edgeLengthPenalty / totalObjective > 0.5) {
        std::cout << "   Edge penalty too large (>50%), decrease edgeLengthPenaltyWeight" << std::endl;
        std::cout << "   Recommended: " << cfg.edgeLengthPenaltyWeight * 0.1 << " (0.1x current)" << std::endl;
    } else {
        std::cout << "   Weight balance looks good (edge penalty: " 
                  << (edgeLengthPenalty / totalObjective * 100) << "%)" << std::endl;
    }
    
    std::cout << "========================================\n" << std::endl;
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
    // Direction signs in angular order (counter-clockwise from East)
    // 0=E(0°), 1=NE(45°), 2=N(90°), 3=NW(135°), 4=W(180°), 5=SW(225°), 6=S(270°), 7=SE(315°)
    switch (dirIdx % 8) {
        case 0: return {1, 0};   // East: +x, 0y
        case 1: return {1, 1};   // NE: +x, +y
        case 2: return {0, 1};   // North: 0x, +y
        case 3: return {-1, 1};  // NW: -x, +y
        case 4: return {-1, 0};  // West: -x, 0y
        case 5: return {-1, -1}; // SW: -x, -y
        case 6: return {0, -1};  // South: 0x, -y
        case 7: return {1, -1};  // SE: +x, -y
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
    // Build coordinate map: start with optimized endpoint coordinates
    for (size_t i = 0; i < nodes.size(); ++i) {
        coordMap[nodes[i].id] = solvedCoords[i];
    }
    // Interpolate interior vertices along sections
    interpolateInteriorVertices(coordMap);

    // Output ALL nodes (endpoints + interpolated interior vertices)
    for (size_t i = 0; i < allNodes.size(); ++i) {
        nlohmann::json nj;
        nj["id"] = allNodes[i].id;
        nj["label"] = allNodes[i].name;
        
        // Use optimized/interpolated coordinate if available, otherwise original
        auto it = coordMap.find(allNodes[i].id);
        if (it != coordMap.end()) {
            nj["metadata"] = {{"x", it->second.first}, {"y", it->second.second}};
        } else {
            nj["metadata"] = {{"x", allNodes[i].x0}, {"y", allNodes[i].y0}};
        }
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
