#ifndef METROMAP_UNIFORM_OPTIMIZER_H
#define METROMAP_UNIFORM_OPTIMIZER_H

#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>

namespace Metro {

class UniformOptimizer {
public:
    struct Config {
        double uniformityWeight;     // Weight for uniform spacing objective (alpha)
        double displacementWeight;   // Weight for displacement from original (beta)
        double minEdgeLengthFactor;  // Minimum edge length as fraction of ideal gap
        double timeLimitSec;
        double mipGap;
        bool logToFile;
        bool allowCrossBend;         // Allow nodes to slide across bend points
        bool enableSpacing;          // Enforce min distance between non-adjacent nodes
        double spacingRadiusFactor;  // Search radius for spacing pairs (multiple of avgEdgeLen)
        double minSpacingFactor;     // Min distance between non-adjacent nodes (multiple of avgEdgeLen)

        double bendSnapFraction;     // Snap node to bend point if within this fraction of idealGap

        Config()
            : uniformityWeight(10.0)
            , displacementWeight(1.0)
            , minEdgeLengthFactor(0.2)
            , timeLimitSec(60.0)
            , mipGap(0.01)
            , logToFile(true)
            , allowCrossBend(false)
            , enableSpacing(true)
            , spacingRadiusFactor(3.0)
            , minSpacingFactor(0.4)
            , bendSnapFraction(0.25)
        {}
    };

    explicit UniformOptimizer(const std::string& octilinearJsonPath);

    void solve(const Config& cfg = Config());
    void writeJson(const std::string& outPath) const;

private:
    struct Node {
        std::string id;
        std::string name;
        double x0 = 0.0;
        double y0 = 0.0;
        double x  = 0.0;  // solved position
        double y  = 0.0;
        int degree = 0;   // number of unique neighbors
    };

    struct Edge {
        std::string sourceId;
        std::string targetId;
        std::vector<std::string> lines;
        double weight = 1.0;
    };

    // A maximal chain of degree-2 nodes between two junction/terminal nodes
    struct Chain {
        std::vector<int> nodeIndices; // ordered: [junction, deg2, deg2, ..., junction]
    };

    // A geometric segment of a chain polyline (consecutive edges with same direction)
    struct Segment {
        double dx = 0.0, dy = 0.0; // unit direction vector
        double length = 0.0;       // segment length
        double arcStart = 0.0;     // cumulative arc length at segment start
    };

    // Polyline description for a chain (used in crossing mode)
    struct Polyline {
        std::vector<Segment> segments;
        // Bend point 2D positions (including start and end junctions)
        std::vector<std::pair<double, double>> bendPoints;
        double totalLength = 0.0;
    };

    // Input
    std::string inputPath;
    std::vector<Node> nodes;
    std::unordered_map<std::string, size_t> idToIndex;
    std::vector<Edge> edges;

    // Adjacency
    std::unordered_map<std::string, std::unordered_set<std::string>> adjacency;

    // Chains
    std::vector<Chain> chains;

    // Chain membership: node index -> chain index (-1 if junction)
    std::vector<int> nodeChainIndex;

    // Average edge length (for spacing reference)
    double avgEdgeLen = 0.0;

    // Crossing-mode outputs (for proper polyline generation in writeJson)
    bool wasCrossingMode = false;
    std::vector<Polyline> chainPolylines;                              // one per chain
    std::vector<std::unordered_map<int, double>> chainNodeT;           // chainNodeT[ci][nodeIdx] = arc-length

    // Pass-through data from input JSON (sections, lines, etc.)
    std::string rawJsonText;

    // Loaders
    void loadJson();
    void computeDegrees();
    void buildAdjacency();
    void findChains();

    // Solvers
    void solveNonCrossing(const Config& cfg);
    void solveCrossing(const Config& cfg);

    // Polyline helpers (for crossing mode)
    Polyline buildPolyline(const Chain& chain) const;
    std::pair<double, double> evalPolyline(const Polyline& pl, double t) const;

    // Direction helpers
    struct Dir8 {
        double dx, dy; // unit direction
    };
    static Dir8 snapToOctilinear(double dx, double dy);
    static double edgeLengthAlongDir(double dx, double dy, const Dir8& dir);
};

} // namespace Metro

#endif // METROMAP_UNIFORM_OPTIMIZER_H
