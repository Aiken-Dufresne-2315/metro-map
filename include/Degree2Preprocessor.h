#ifndef _Metro_Degree2Preprocessor_H
#define _Metro_Degree2Preprocessor_H

#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>

#include "BaseSectionProperty.h"

namespace Metro {

/**
 * @brief Represents a degree-2 path (chain of degree-2 vertices between junction/terminal nodes)
 */
struct Degree2Path {
    std::vector<std::string> vertexIDs;    // Ordered list of vertex IDs in path (including endpoints)
    std::string lineId;                    // Line ID this path belongs to
    bool isCycle;                          // True if path forms a cycle
};

/**
 * @brief Preprocessor that applies Douglas-Peucker simplification to degree-2 paths
 * 
 * This preprocessor:
 * 1. Identifies all degree-2 paths in the metro network
 * 2. Applies Douglas-Peucker algorithm to find optimal break points
 * 3. Creates sections with uniform vertex distribution
 */
class Degree2Preprocessor {
public:
    /**
     * @brief Configuration for the preprocessor
     */
    struct Config {
        double tolerancePercent;  // Douglas-Peucker tolerance as percentage of path length
        int minSectionEdges;      // Minimum edges per section
        
        Config() : tolerancePercent(0.03), minSectionEdges(1) {}
    };

    /**
     * @brief Result of preprocessing
     */
    struct Result {
        std::vector<BaseSectionProperty> sections;
        std::unordered_map<std::string, std::pair<double, double>> newCoords;  // vertex ID -> (x, y)
    };

public:
    Degree2Preprocessor(const std::string& inputJsonPath);

    /**
     * @brief Run the preprocessing
     * @param cfg Configuration parameters
     * @return Preprocessing result with sections and new coordinates
     */
    Result process(const Config& cfg = Config());

    /**
     * @brief Write result to JSON file
     * @param outPath Output file path
     * @param result Preprocessing result
     */
    void writeJson(const std::string& outPath, const Result& result) const;

    /**
     * @brief Write result to JSON file with only section endpoints (no interpolated internal vertices)
     * @param outPath Output file path
     * @param result Preprocessing result
     */
    void writeJsonEndpointsOnly(const std::string& outPath, const Result& result) const;

    /**
     * @brief Get identified degree-2 paths (for debugging)
     */
    const std::vector<Degree2Path>& getDegree2Paths() const { return degree2Paths; }

private:
    // Input data
    std::string inputPath;
    
    struct Vertex {
        std::string id;
        std::string name;
        double x, y;
    };
    
    struct Edge {
        std::string sourceId;
        std::string targetId;
        std::vector<std::string> lines;
        double weight;
    };

    std::vector<Vertex> vertices;
    std::vector<Edge> edges;
    std::unordered_map<std::string, std::string> lineColors;  // lineId -> color
    std::unordered_map<std::string, size_t> idToIdx;          // vertex ID -> index in vertices

    // Computed data
    std::unordered_map<std::string, int> vertexDegree;        // per-line degree
    std::vector<Degree2Path> degree2Paths;

    // Methods
    void loadJson();
    void computeDegrees();
    void findDegree2Paths();
    
    /**
     * @brief Douglas-Peucker algorithm to find break points
     * @param path The degree-2 path
     * @param tolerance Maximum perpendicular distance tolerance
     * @return Indices of break points within the path (including start and end)
     */
    std::vector<size_t> douglasPeucker(const Degree2Path& path, double tolerance) const;
    
    /**
     * @brief Recursive helper for Douglas-Peucker
     */
    void douglasPeuckerRecursive(
        const std::vector<std::pair<double, double>>& points,
        size_t start, size_t end,
        double tolerance,
        std::vector<bool>& keep
    ) const;

    /**
     * @brief Calculate perpendicular distance from point to line segment
     */
    double perpendicularDistance(
        double px, double py,
        double x1, double y1,
        double x2, double y2
    ) const;

    /**
     * @brief Calculate total path length
     */
    double pathLength(const Degree2Path& path) const;

    /**
     * @brief Compute direction vector (normalized to -1, 0, 1 style)
     */
    std::pair<int, int> computeDirection(double dx, double dy) const;
};

} // namespace Metro

#endif // _Metro_Degree2Preprocessor_H
