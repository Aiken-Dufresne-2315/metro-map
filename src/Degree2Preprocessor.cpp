#include "Degree2Preprocessor.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <queue>
#include <iostream>
#include <iomanip>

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
        e.weight = edge["metadata"]["time"].get<double>();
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

    for (const auto& e : edges) {
        globalDegree[e.sourceId]++;
        globalDegree[e.targetId]++;
        for (const auto& line : e.lines) {
            vertexLines[e.sourceId].insert(line);
            vertexLines[e.targetId].insert(line);
        }
    }

    // A vertex is a junction if:
    // 1. It has degree != 2 globally, OR
    // 2. It belongs to multiple lines (transfer station)
    for (const auto& v : vertices) {
        int deg = globalDegree[v.id];
        int numLines = static_cast<int>(vertexLines[v.id].size());
        
        // Store effective degree: if junction, mark as 999; otherwise store actual degree
        if (deg != 2 || numLines > 1) {
            vertexDegree[v.id] = 999;  // Junction marker
        } else {
            vertexDegree[v.id] = deg;
        }
    }

    int junctionCount = 0;
    for (const auto& kv : vertexDegree) {
        if (kv.second == 999) junctionCount++;
    }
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
        std::unordered_set<std::string> visited;

        for (const std::string& startId : lineJunctions) {
            for (const std::string& nextId : adj[startId]) {
                // Check if we've already traversed this direction
                if (visited.count(nextId) && lineJunctions.count(nextId)) continue;

                Degree2Path path;
                path.lineId = lineId;
                path.isCycle = false;
                path.vertexIDs.push_back(startId);

                std::string prev = startId;
                std::string cur = nextId;

                while (true) {
                    path.vertexIDs.push_back(cur);
                    visited.insert(cur);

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

                // Only add path if it has at least 3 vertices (at least 1 internal degree-2 vertex)
                if (path.vertexIDs.size() >= 3) {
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
        if (path.vertexIDs.size() < 3) continue;  // No internal vertices to simplify

        double len = pathLength(path);
        double tolerance = len * cfg.tolerancePercent;

        // Apply Douglas-Peucker
        std::vector<size_t> breakPoints = douglasPeucker(path, tolerance);

        std::cout << "[Preprocessor] Line " << path.lineId 
                  << ": path with " << path.vertexIDs.size() << " vertices"
                  << " -> " << breakPoints.size() << " break points"
                  << " (" << (breakPoints.size() - 1) << " sections)" << std::endl;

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

} // namespace Metro
