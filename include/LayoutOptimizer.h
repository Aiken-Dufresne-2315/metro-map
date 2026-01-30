#ifndef METROMAP_LAYOUT_OPTIMIZER_H
#define METROMAP_LAYOUT_OPTIMIZER_H

#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "BaseVertexProperty.h"
#include "BaseEdgeProperty.h"

namespace Metro {

struct OptimizeWeights {
    double disp = 1.0;
    double bend = 1.0;
    double dir45 = 1.0;
    double overlap = 1.0;
    double cross = 1.0;
    double block = 1.0;
};

struct OptimizeConfig {
    double paddingMultiplier = 10.0; // bbox padding in multiples of d
    OptimizeWeights w;
    bool enableLazyCross = true;
};

class LayoutOptimizer {
public:
    explicit LayoutOptimizer(const std::string& inputJsonPath);

    // Build model and solve. Throws on errors.
    void solve(const OptimizeConfig& cfg);

    // Write optimized results.
    void writeJson(const std::string& outPath) const;

private:
    struct Node {
        std::string sid;    // original string ID
        unsigned int uid;   // internal UID
        std::string name;
        double ox;          // original x
        double oy;          // original y
        int gx0;            // original grid x (scaled by d)
        int gy0;            // original grid y
        double xVal = 0.0;  // optimized x (scaled by d)
        double yVal = 0.0;  // optimized y
    };

    struct Edge {
        int u; // node index
        int v; // node index
        std::string lineStr;
        std::vector<std::string> lines; // split line IDs
        double w = 1.0;
        int dirIndex = -1; // chosen direction index 0..7
    };

    struct LinePath {
        std::string lineId;
        std::vector<int> verts; // ordered vertex indices along this line
    };

    // Internal helpers
    void loadJson();
    void buildGrid(double paddingMult);
    void buildLinePaths();
    void buildAndSolveModel(const OptimizeConfig& cfg);

    // Data
    std::string inputPath;
    std::vector<Node> nodes;
    std::vector<Edge> edges;
    std::map<std::string, std::string> lineColors;

    // Mapping helpers
    std::unordered_map<std::string, unsigned int> str2uid;
    std::vector<std::string> uid2str;

    // Grid params
    double d = 1.0;        // step length in original units
    int gxMin = 0, gxMax = 0, gyMin = 0, gyMax = 0;

    // Line paths
    std::vector<LinePath> linePaths;
};

} // namespace Metro

#endif // METROMAP_LAYOUT_OPTIMIZER_H
