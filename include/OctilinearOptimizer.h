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
        double neighborRadiusFactor;
        double minSpacingFactor;
        double angleToleranceDeg;
        double minTurnDeg;
        double timeLimitSec;
        double mipGap;
        bool logToFile;
        bool enableSpacing;
        bool enableSeparation;
        bool enableCircularOrder;
        
        Config()
            : neighborRadiusFactor(2.0)
            , minSpacingFactor(1.0)
            , angleToleranceDeg(22.5)
            , minTurnDeg(45.0)
            , timeLimitSec(240.0)
            , mipGap(0.05)
            , logToFile(true)
            , enableSpacing(true)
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
    std::vector<Node> nodes;
    std::unordered_map<std::string, size_t> idToIndex;
    std::vector<Edge> edges;
    std::vector<Section> sections;
    std::unordered_map<std::string, std::string> lineColors;

    // Geometry helpers
    double d = 1.0; // average Chebyshev edge length in the input layout
    double minX = 0.0, maxX = 0.0, minY = 0.0, maxY = 0.0;

    // Neighbor map: node index -> nearby node indices within radius
    std::vector<std::vector<int>> neighborMap;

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

    // Math helpers
    static double chebyshev(double x1, double y1, double x2, double y2);
    static double angleRadians(double dx, double dy);
    static std::pair<int, int> dirToSigns(int dirIdx);

    // Writing helpers
    void interpolateInteriorVertices(std::unordered_map<std::string, std::pair<double, double>>& coords) const;
};

} // namespace Metro

#endif // METROMAP_OCTILINEAR_OPTIMIZER_H
