#include "Degree2Preprocessor.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <queue>
#include <iostream>
#include <iomanip>
#include <set>

#include <nlohmann/json.hpp>

namespace Metro {

using json = nlohmann::json;

Degree2Preprocessor::Degree2Preprocessor(const std::string& inputJsonPath)
    : inputPath(inputJsonPath) {
    loadJson();
}

void Degree2Preprocessor::loadJson() {
    std::ifstream ifs(inputPath);
    if (!ifs.is_open()) {
        throw std::runtime_error("Cannot open input file: " + inputPath);
    }

    json j;
    ifs >> j;

    // Load vertices
    vertices.clear();
    for (const auto& node : j["nodes"]) {
        Vertex v;
        v.id = node["id"].get<std::string>();
        v.name = node["label"].get<std::string>();
        v.x = node["metadata"]["x"].get<double>();
        v.y = node["metadata"]["y"].get<double>();
        idToIdx[v.id] = vertices.size();
        vertices.push_back(v);
    }

    // Load edges
    edges.clear();
    for (const auto& edge : j["edges"]) {
        Edge e;
        e.sourceId = edge["source"].get<std::string>();
        e.targetId = edge["target"].get<std::string>();
        auto& meta = edge["metadata"];
        e.weight = (meta.contains("time") && !meta["time"].is_null())
                   ? meta["time"].get<double>() : 1.0;
        for (const auto& line : edge["metadata"]["lines"]) {
            e.lines.push_back(line.get<std::string>());
        }
        edges.push_back(e);
    }

    // Load line colors
    lineColors.clear();
    for (const auto& line : j["lines"]) {
        std::string id = line["id"].get<std::string>();
        std::string color = line["color"].get<std::string>();
        lineColors[id] = color;
    }

    std::cout << "[Preprocessor] Loaded " << vertices.size() << " vertices, " 
              << edges.size() << " edges, " << lineColors.size() << " lines" << std::endl;
}

void Degree2Preprocessor::computeDegrees() {
    // For each line, compute vertex degrees
    // A vertex's degree on a line = number of edges of that line incident to it
    vertexDegree.clear();

    // We compute global degree (across all lines) for identifying junctions
    std::unordered_map<std::string, std::unordered_set<std::string>> vertexLines;
    std::unordered_map<std::string, int> globalDegree;
    std::unordered_map<std::string, std::unordered_set<std::string>> uniqueNeighbors;  // vertex -> unique neighbors

    for (const auto& e : edges) {
        globalDegree[e.sourceId]++;
        globalDegree[e.targetId]++;
        uniqueNeighbors[e.sourceId].insert(e.targetId);
        uniqueNeighbors[e.targetId].insert(e.sourceId);
        for (const auto& line : e.lines) {
            vertexLines[e.sourceId].insert(line);
            vertexLines[e.targetId].insert(line);
        }
    }

    // A vertex is a junction if it has more than 2 unique neighbors.
    // 
    // Key insight: For parallel/shared lines (e.g., U1 and U3 sharing the same track),
    // a station may belong to multiple lines but still only have 2 unique neighbors.
    // Such stations should be treated as degree-2 vertices for simplification purposes.
    //
    // Examples of degree-2 vertices:
    // - Classic: degree=2, 1 line, 2 unique neighbors
    // - Shared lines: degree=2, 2+ lines, but still only 2 unique neighbors
    // 
    // Examples of junctions:
    // - Terminal: degree=1, 1 unique neighbor
    // - Fork: degree=3+, 3+ unique neighbors
    // - Transfer station: degree=2+, but connects to 3+ unique neighbors
    
    for (const auto& v : vertices) {
        int numUniqueNeighbors = static_cast<int>(uniqueNeighbors[v.id].size());
        
        if (numUniqueNeighbors == 2) {
            // Exactly 2 unique neighbors = degree-2 vertex (even if on multiple shared lines)
            vertexDegree[v.id] = 2;
        } else {
            // Terminal (1 neighbor) or junction (3+ neighbors)
            vertexDegree[v.id] = 999;  // Junction/terminal marker
        }
    }

    int junctionCount = 0;
    int degree2Count = 0;
    for (const auto& kv : vertexDegree) {
        if (kv.second == 999) junctionCount++;
        else degree2Count++;
    }
    std::cout << "[Preprocessor] Found " << junctionCount << " junctions/terminals, " 
              << degree2Count << " degree-2 vertices" << std::endl;
    std::cout << "[Preprocessor] Found " << junctionCount << " junctions/terminals" << std::endl;
}

void Degree2Preprocessor::findDegree2Paths() {
    degree2Paths.clear();

    // Build per-line adjacency
    // For each line, find chains of degree-2 vertices
    std::unordered_map<std::string, std::vector<size_t>> lineEdges;  // lineId -> edge indices
    for (size_t i = 0; i < edges.size(); ++i) {
        for (const auto& line : edges[i].lines) {
            lineEdges[line].push_back(i);
        }
    }

    for (const auto& kv : lineEdges) {
        const std::string& lineId = kv.first;
        const auto& edgeIndices = kv.second;

        // Build adjacency for this line
        std::unordered_map<std::string, std::vector<std::string>> adj;
        std::unordered_map<std::string, int> lineDegree;

        for (size_t ei : edgeIndices) {
            const auto& e = edges[ei];
            adj[e.sourceId].push_back(e.targetId);
            adj[e.targetId].push_back(e.sourceId);
            lineDegree[e.sourceId]++;
            lineDegree[e.targetId]++;
        }

        // Find junctions on this line (degree != 2 on this line, or global junction)
        std::unordered_set<std::string> lineJunctions;
        for (const auto& p : lineDegree) {
            if (p.second != 2 || vertexDegree[p.first] == 999) {
                lineJunctions.insert(p.first);
            }
        }

        // BFS/DFS from each junction to find degree-2 chains
        // Use a set of traversed edges (as sorted pairs) to avoid duplicates
        std::set<std::pair<std::string, std::string>> traversedEdges;

        for (const std::string& startId : lineJunctions) {
            for (const std::string& nextId : adj[startId]) {
                // Create a canonical edge representation (smaller ID first)
                std::pair<std::string, std::string> edge = 
                    (startId < nextId) ? std::make_pair(startId, nextId) : std::make_pair(nextId, startId);
                
                // Skip if this edge has already been traversed
                if (traversedEdges.count(edge)) continue;

                Degree2Path path;
                path.lineId = lineId;
                path.isCycle = false;
                path.vertexIDs.push_back(startId);

                std::string prev = startId;
                std::string cur = nextId;

                while (true) {
                    path.vertexIDs.push_back(cur);
                    
                    // Record this edge as traversed
                    std::pair<std::string, std::string> curEdge = 
                        (prev < cur) ? std::make_pair(prev, cur) : std::make_pair(cur, prev);
                    traversedEdges.insert(curEdge);

                    if (lineJunctions.count(cur)) {
                        // Reached another junction, end of path
                        break;
                    }

                    // Find next vertex (not prev)
                    std::string next;
                    bool found = false;
                    for (const std::string& neighbor : adj[cur]) {
                        if (neighbor != prev) {
                            next = neighbor;
                            found = true;
                            break;
                        }
                    }

                    if (!found) break;  // Dead end (shouldn't happen for degree-2)
                    
                    prev = cur;
                    cur = next;
                }

                // Add path if it has at least 2 vertices (including direct junction-to-junction edges)
                if (path.vertexIDs.size() >= 2) {
                    degree2Paths.push_back(path);
                }
            }
        }
    }

    std::cout << "[Preprocessor] Found " << degree2Paths.size() << " degree-2 paths" << std::endl;
}

double Degree2Preprocessor::perpendicularDistance(
    double px, double py,
    double x1, double y1,
    double x2, double y2
) const {
    double dx = x2 - x1;
    double dy = y2 - y1;
    double lineLenSq = dx * dx + dy * dy;

    if (lineLenSq < 1e-12) {
        // Degenerate line segment (points coincide)
        return std::sqrt((px - x1) * (px - x1) + (py - y1) * (py - y1));
    }

    // Project point onto line, then compute distance
    // Using cross product formula: |cross| / |line|
    double cross = std::abs((py - y1) * dx - (px - x1) * dy);
    return cross / std::sqrt(lineLenSq);
}

void Degree2Preprocessor::douglasPeuckerRecursive(
    const std::vector<std::pair<double, double>>& points,
    size_t start, size_t end,
    double tolerance,
    std::vector<bool>& keep
) const {
    if (end <= start + 1) return;  // No points between start and end

    double maxDist = 0.0;
    size_t maxIdx = start;

    double x1 = points[start].first, y1 = points[start].second;
    double x2 = points[end].first, y2 = points[end].second;

    for (size_t i = start + 1; i < end; ++i) {
        double dist = perpendicularDistance(
            points[i].first, points[i].second,
            x1, y1, x2, y2
        );
        if (dist > maxDist) {
            maxDist = dist;
            maxIdx = i;
        }
    }

    if (maxDist > tolerance) {
        keep[maxIdx] = true;
        douglasPeuckerRecursive(points, start, maxIdx, tolerance, keep);
        douglasPeuckerRecursive(points, maxIdx, end, tolerance, keep);
    }
}

std::vector<size_t> Degree2Preprocessor::douglasPeucker(
    const Degree2Path& path,
    double tolerance
) const {
    size_t n = path.vertexIDs.size();
    if (n <= 2) {
        return {0, n - 1};
    }

    // Extract coordinates
    std::vector<std::pair<double, double>> points;
    points.reserve(n);
    for (const std::string& vid : path.vertexIDs) {
        size_t idx = idToIdx.at(vid);
        points.emplace_back(vertices[idx].x, vertices[idx].y);
    }

    // Initialize keep array: always keep first and last
    std::vector<bool> keep(n, false);
    keep[0] = true;
    keep[n - 1] = true;

    // Recursive simplification
    douglasPeuckerRecursive(points, 0, n - 1, tolerance, keep);

    // Collect indices to keep
    std::vector<size_t> result;
    for (size_t i = 0; i < n; ++i) {
        if (keep[i]) result.push_back(i);
    }

    return result;
}

double Degree2Preprocessor::pathLength(const Degree2Path& path) const {
    double len = 0.0;
    for (size_t i = 1; i < path.vertexIDs.size(); ++i) {
        size_t idx1 = idToIdx.at(path.vertexIDs[i - 1]);
        size_t idx2 = idToIdx.at(path.vertexIDs[i]);
        double dx = vertices[idx2].x - vertices[idx1].x;
        double dy = vertices[idx2].y - vertices[idx1].y;
        len += std::sqrt(dx * dx + dy * dy);
    }
    return len;
}

std::pair<int, int> Degree2Preprocessor::computeDirection(double dx, double dy) const {
    // Normalize to -1, 0, 1 based on sign
    int dirX = (dx > 1e-9) ? 1 : (dx < -1e-9 ? -1 : 0);
    int dirY = (dy > 1e-9) ? 1 : (dy < -1e-9 ? -1 : 0);
    return {dirX, dirY};
}

Degree2Preprocessor::Result Degree2Preprocessor::process(const Config& cfg) {
    std::cout << "[Preprocessor] Starting degree-2 path preprocessing..." << std::endl;
    std::cout << "[Preprocessor] Tolerance: " << (cfg.tolerancePercent * 100) << "% of path length" << std::endl;

    computeDegrees();
    findDegree2Paths();

    Result result;

    // Initialize new coords with original coords
    for (const auto& v : vertices) {
        result.newCoords[v.id] = {v.x, v.y};
    }

    int totalSections = 0;
    int totalSimplifiedVertices = 0;

    for (const auto& path : degree2Paths) {
        std::vector<size_t> breakPoints;
        
        if (path.vertexIDs.size() < 3) {
            // Direct connection between junctions (no internal vertices)
            // Create a single section with just source and target
            breakPoints = {0, 1};
            std::cout << "[Preprocessor] Line " << path.lineId 
                      << ": direct junction-to-junction edge (1 section)" << std::endl;
        } else {
            // Apply Douglas-Peucker for paths with internal vertices
            double len = pathLength(path);
            double tolerance = len * cfg.tolerancePercent;
            breakPoints = douglasPeucker(path, tolerance);
            
            std::cout << "[Preprocessor] Line " << path.lineId 
                      << ": path with " << path.vertexIDs.size() << " vertices"
                      << " -> " << breakPoints.size() << " break points"
                      << " (" << (breakPoints.size() - 1) << " sections)" << std::endl;
        }

        // Create sections between consecutive break points
        for (size_t i = 0; i + 1 < breakPoints.size(); ++i) {
            size_t startIdx = breakPoints[i];
            size_t endIdx = breakPoints[i + 1];

            std::string startVid = path.vertexIDs[startIdx];
            std::string endVid = path.vertexIDs[endIdx];

            size_t startVertexIdx = idToIdx.at(startVid);
            size_t endVertexIdx = idToIdx.at(endVid);

            double x1 = vertices[startVertexIdx].x;
            double y1 = vertices[startVertexIdx].y;
            double x2 = vertices[endVertexIdx].x;
            double y2 = vertices[endVertexIdx].y;

            // Compute direction
            auto dir = computeDirection(x2 - x1, y2 - y1);

            // Create section
            BaseSectionProperty section;
            section.setID(path.lineId + "_sec_" + std::to_string(totalSections));
            section.setColor(lineColors.count(path.lineId) ? lineColors.at(path.lineId) : "#000000");
            section.setSourceID(startVid);
            section.setTargetID(endVid);
            section.setDirection(dir);
            section.setValid(true);

            // Collect vertex IDs in this section
            std::vector<std::string> sectionVertexIDs;
            std::vector<unsigned int> sectionEdgeIDs;  // We don't have edge IDs readily, skip for now

            for (size_t j = startIdx; j <= endIdx; ++j) {
                sectionVertexIDs.push_back(path.vertexIDs[j]);
            }
            section.setVertexIDs(sectionVertexIDs);
            section.setVertexCount(static_cast<unsigned int>(sectionVertexIDs.size()));

            result.sections.push_back(section);
            totalSections++;

            // Distribute internal vertices uniformly along the section line
            size_t numPoints = endIdx - startIdx + 1;
            if (numPoints > 2) {
                for (size_t j = startIdx + 1; j < endIdx; ++j) {
                    // Parameter t in [0, 1]
                    double t = static_cast<double>(j - startIdx) / static_cast<double>(numPoints - 1);
                    double newX = x1 + t * (x2 - x1);
                    double newY = y1 + t * (y2 - y1);

                    std::string vid = path.vertexIDs[j];
                    result.newCoords[vid] = {newX, newY};
                    totalSimplifiedVertices++;
                }
            }
        }
    }

    std::cout << "[Preprocessor] Created " << totalSections << " sections" << std::endl;
    std::cout << "[Preprocessor] Repositioned " << totalSimplifiedVertices << " internal vertices" << std::endl;

    return result;
}

void Degree2Preprocessor::writeJson(const std::string& outPath, const Result& result) const {
    json j;
    j["nodes"] = json::array();
    j["edges"] = json::array();
    j["lines"] = json::array();
    j["sections"] = json::array();

    // Write nodes with new coordinates
    for (const auto& v : vertices) {
        json nj;
        nj["id"] = v.id;
        nj["label"] = v.name;
        
        auto it = result.newCoords.find(v.id);
        if (it != result.newCoords.end()) {
            nj["metadata"] = {{"x", it->second.first}, {"y", it->second.second}};
        } else {
            nj["metadata"] = {{"x", v.x}, {"y", v.y}};
        }
        j["nodes"].push_back(nj);
    }

    // Write edges with new polylines
    for (const auto& e : edges) {
        json ej;
        ej["source"] = e.sourceId;
        ej["target"] = e.targetId;
        ej["relation"] = "subway";

        json meta;
        meta["time"] = e.weight;
        meta["lines"] = json::array();
        for (const auto& line : e.lines) {
            meta["lines"].push_back(line);
        }
        ej["metadata"] = meta;

        // Polyline with new coordinates
        auto srcIt = result.newCoords.find(e.sourceId);
        auto tgtIt = result.newCoords.find(e.targetId);
        
        double sx = (srcIt != result.newCoords.end()) ? srcIt->second.first : vertices[idToIdx.at(e.sourceId)].x;
        double sy = (srcIt != result.newCoords.end()) ? srcIt->second.second : vertices[idToIdx.at(e.sourceId)].y;
        double tx = (tgtIt != result.newCoords.end()) ? tgtIt->second.first : vertices[idToIdx.at(e.targetId)].x;
        double ty = (tgtIt != result.newCoords.end()) ? tgtIt->second.second : vertices[idToIdx.at(e.targetId)].y;

        ej["polyline"] = json::array({
            json{{"x", sx}, {"y", sy}},
            json{{"x", tx}, {"y", ty}}
        });

        j["edges"].push_back(ej);
    }

    // Write lines
    for (const auto& kv : lineColors) {
        json lj;
        lj["id"] = kv.first;
        lj["color"] = kv.second;
        lj["group"] = nullptr;
        j["lines"].push_back(lj);
    }

    // Write sections
    for (const auto& sec : result.sections) {
        json sj;
        sj["id"] = sec.getID();
        sj["color"] = sec.getColor();
        sj["sourceID"] = sec.getSourceIDStr();
        sj["targetID"] = sec.getTargetIDStr();
        sj["direction"] = {sec.getDirection().first, sec.getDirection().second};
        sj["vertexCount"] = sec.getVertexCount();
        
        sj["vertexIDs"] = json::array();
        for (const auto& vid : sec.getVertexIDStrs()) {
            sj["vertexIDs"].push_back(vid);
        }
        
        j["sections"].push_back(sj);
    }

    std::ofstream ofs(outPath);
    ofs << j.dump(2);

    std::cout << "[Preprocessor] Output written to " << outPath << std::endl;
}

void Degree2Preprocessor::writeJsonEndpointsOnly(const std::string& outPath, const Result& result) const {
    json j;
    j["nodes"] = json::array();
    j["edges"] = json::array();
    j["lines"] = json::array();
    j["sections"] = json::array();

    // Compute average edge length from original edges (Chebyshev distance)
    double sumEdgeLen = 0.0;
    int edgeCount = 0;
    for (const auto& e : edges) {
        auto itS = idToIdx.find(e.sourceId);
        auto itT = idToIdx.find(e.targetId);
        if (itS == idToIdx.end() || itT == idToIdx.end()) continue;
        double sx = vertices[itS->second].x;
        double sy = vertices[itS->second].y;
        double tx = vertices[itT->second].x;
        double ty = vertices[itT->second].y;
        double dist = std::max(std::fabs(tx - sx), std::fabs(ty - sy));  // Chebyshev
        if (dist > 0) {
            sumEdgeLen += dist;
            ++edgeCount;
        }
    }
    double avgEdgeLen = (edgeCount > 0) ? sumEdgeLen / edgeCount : 1.0;
    std::cout << "[Preprocessor] Original average edge length: " << avgEdgeLen 
              << " (from " << edgeCount << " edges)" << std::endl;

    // Store metadata including average edge length
    j["metadata"] = {
        {"originalEdgeCount", edgeCount},
        {"averageEdgeLength", avgEdgeLen}
    };

    // Collect all section endpoints (no internal vertices)
    std::unordered_set<std::string> endpointIDs;
    for (const auto& sec : result.sections) {
        endpointIDs.insert(sec.getSourceIDStr());
        endpointIDs.insert(sec.getTargetIDStr());
    }

    // Write only endpoint nodes with original coordinates
    for (const auto& v : vertices) {
        if (endpointIDs.count(v.id) > 0) {
            json nj;
            nj["id"] = v.id;
            nj["label"] = v.name;
            nj["metadata"] = {{"x", v.x}, {"y", v.y}};
            j["nodes"].push_back(nj);
        }
    }

    // Write edges only between section endpoints
    for (const auto& sec : result.sections) {
        json ej;
        ej["source"] = sec.getSourceIDStr();
        ej["target"] = sec.getTargetIDStr();
        ej["relation"] = "subway";

        json meta;
        meta["time"] = 1.0;  // default weight
        meta["lines"] = json::array();
        // We could infer line from section color/ID, but for now keep simple
        ej["metadata"] = meta;

        // Polyline with original endpoint coordinates
        size_t srcIdx = idToIdx.at(sec.getSourceIDStr());
        size_t tgtIdx = idToIdx.at(sec.getTargetIDStr());
        double sx = vertices[srcIdx].x;
        double sy = vertices[srcIdx].y;
        double tx = vertices[tgtIdx].x;
        double ty = vertices[tgtIdx].y;

        ej["polyline"] = json::array({
            json{{"x", sx}, {"y", sy}},
            json{{"x", tx}, {"y", ty}}
        });

        j["edges"].push_back(ej);
    }

    // Write lines
    for (const auto& kv : lineColors) {
        json lj;
        lj["id"] = kv.first;
        lj["color"] = kv.second;
        lj["group"] = nullptr;
        j["lines"].push_back(lj);
    }

    // Write sections (only with source and target, vertexIDs contains only endpoints)
    for (const auto& sec : result.sections) {
        json sj;
        sj["id"] = sec.getID();
        sj["color"] = sec.getColor();
        sj["sourceID"] = sec.getSourceIDStr();
        sj["targetID"] = sec.getTargetIDStr();
        sj["direction"] = {sec.getDirection().first, sec.getDirection().second};
        sj["vertexCount"] = 2;  // Only source and target
        
        sj["vertexIDs"] = json::array();
        sj["vertexIDs"].push_back(sec.getSourceIDStr());
        sj["vertexIDs"].push_back(sec.getTargetIDStr());
        
        j["sections"].push_back(sj);
    }

    std::ofstream ofs(outPath);
    ofs << j.dump(2);

    std::cout << "[Preprocessor] Endpoints-only output written to " << outPath << std::endl;
}

} // namespace Metro
