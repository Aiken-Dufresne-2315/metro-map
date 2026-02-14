#ifndef METROMAP_OCTILINEAR_OPTIMIZER_H
#define METROMAP_OCTILINEAR_OPTIMIZER_H

#include <array>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>

namespace Metro {

class OctilinearOptimizer {
public:
    struct Config {
        double neighborRadiusFactor;   // Radius for non-adjacent spacing (multiple of d)
        double minSpacingFactor;        // Min distance for non-adjacent nodes (multiple of d)
        double minEdgeLengthFactor;     // Min edge length for connected nodes (multiple of d)
        double edgeLengthPenaltyWeight; // Soft constraint: penalty weight for short edges (0 = disabled)
        double angleToleranceDeg;
        double minTurnDeg;
        double timeLimitSec;
        double mipGap;
        bool logToFile;
        bool enableSpacing;             // Enable non-adjacent node spacing
        bool enableMinEdgeLength;       // Enable minimum edge length for sections
        bool enablePointToEdgeDistance; // Enable point-to-edge distance constraint
        double pointToEdgeRadiusFactor; // Radius for point-edge pair filtering (multiple of d)
        double minPointToEdgeDistFactor; // Min distance from point to non-incident edge (multiple of d)
        bool enableSeparation;
        bool enableCircularOrder;
        
        Config()
            : neighborRadiusFactor(3.0)     // Search within 3x average section length
            , minSpacingFactor(1.0)         // Non-adjacent nodes must be >= xxx * d apart
            , minEdgeLengthFactor(1.0)      // Connected nodes must be >= xxx * d apart
            , edgeLengthPenaltyWeight(100.0) // Soft penalty for edges shorter than minEdgeLen
            , angleToleranceDeg(22.5)
            , minTurnDeg(45.0)
            , timeLimitSec(240.0)
            , mipGap(0.05)
            , logToFile(true)
            , enableSpacing(true)
            , enableMinEdgeLength(true)     // Enable by default
            , enablePointToEdgeDistance(true) // Enable by default
            , pointToEdgeRadiusFactor(2.0)  // Check point-edge pairs within 2*d
            , minPointToEdgeDistFactor(0.3) // Min distance: 0.3*d
            , enableSeparation(false)
            , enableCircularOrder(false)
        {}
    };

    explicit OctilinearOptimizer(const std::string& preprocessedJsonPath);

    void solve(const Config& cfg = Config());
    void writeJson(const std::string& outPath) const;

    double getStep() const { return d; }

private:
    struct Node {
        std::string id;
        std::string name;
        double x0 = 0.0;
        double y0 = 0.0;
        bool movable = false;
    };

    struct Edge {
        std::string sourceId;
        std::string targetId;
        std::vector<std::string> lines;
        double weight = 1.0;
    };

    struct Section {
        std::string id;
        std::string lineId;
        std::string color;
        std::string sourceId;
        std::string targetId;
        std::vector<std::string> vertexIds; // ordered vertices, includes endpoints
    };

    // Input
    std::string inputPath;
    std::vector<Node> nodes;          // Only section endpoints (for optimization)
    std::vector<Node> allNodes;       // All nodes (for output)
    std::unordered_map<std::string, size_t> idToIndex;      // endpoint id -> index in nodes
    std::unordered_map<std::string, size_t> allIdToIndex;   // all node id -> index in allNodes
    std::vector<Edge> edges;
    std::vector<Section> sections;
    std::unordered_map<std::string, std::string> lineColors;

    // Geometry helpers
    double d = 1.0; // average Chebyshev edge length in the input layout
    double minX = 0.0, maxX = 0.0, minY = 0.0, maxY = 0.0;

    // Neighbor map: node index -> nearby node indices within radius
    std::vector<std::vector<int>> neighborMap;
    
    // Node to lines mapping: nodeId -> set of lineIds passing through this node
    std::unordered_map<std::string, std::unordered_set<std::string>> nodeLinesMap;

    struct Incident {
        int sectionIdx = -1;
        bool asSource = true;      // true if node is section.sourceId
        int otherNode = -1;        // index of the opposite endpoint
        double angle = 0.0;        // input angle from this node to the other
    };

    std::vector<std::vector<Incident>> incidents; // per node

    // Solution storage
    std::vector<std::pair<double, double>> solvedCoords; // by node index
    std::vector<int> solvedDirIndex; // per section, chosen direction 0..7

    // Loaders and builders
    void loadJson();
    void computeAverageStep();
    void buildBounds();
    void buildNeighborMap(double radius);
    void buildIncidents();
    void buildNodeLinesMap(); // Build map: nodeId -> set of lineIds
    
    // Point-to-edge filtering
    struct NodeSectionPair {
        int nodeIdx;
        int sectionIdx;
        double initDist; // Initial distance for reference
    };
    std::vector<NodeSectionPair> buildPointEdgePairs(double radius);
    bool shareLines(const std::string& nodeId, const Section& section) const;

    // Math helpers
    static double chebyshev(double x1, double y1, double x2, double y2);
    static double angleRadians(double dx, double dy);
    static std::pair<int, int> dirToSigns(int dirIdx);

    // Writing helpers
    void interpolateInteriorVertices(std::unordered_map<std::string, std::pair<double, double>>& coords) const;
};

} // namespace Metro

#endif // METROMAP_OCTILINEAR_OPTIMIZER_H
