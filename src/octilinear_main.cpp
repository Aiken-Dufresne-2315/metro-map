#include <filesystem>
#include <iostream>

#include "OctilinearOptimizer.h"

// Get project root directory (where input/ and output/ folders are)
std::filesystem::path getProjectRoot() {
    // Try to find the project root by looking for input/ folder
    std::filesystem::path current = std::filesystem::current_path();
    
    // If we're in build/, go up one level
    if (current.filename() == "build") {
        current = current.parent_path();
    }
    
    // Verify we found the right directory
    if (std::filesystem::exists(current / "input") || std::filesystem::exists(current / "output")) {
        return current;
    }
    
    return std::filesystem::current_path();
}

int main(int argc, char** argv) {
    using namespace Metro;
    
    std::filesystem::path projectRoot = getProjectRoot();
    std::string defaultInput = (projectRoot / "output" / "preprocessed.json").string();
    std::string defaultOutput = (projectRoot / "output" / "octilinear_optimized.json").string();
    
    std::string input = (argc >= 2) ? argv[1] : defaultInput;
    std::string output = (argc >= 3) ? argv[2] : defaultOutput;

    try {
        OctilinearOptimizer optimizer(input);
        OctilinearOptimizer::Config cfg;
        cfg.timeLimitSec = 300.0;           // 增加求解时间
        cfg.mipGap = 0.35;                  // MIP gap
        cfg.neighborRadiusFactor = 2.5;     // 邻接范围
        cfg.minEdgeLengthFactor = 0.6;      // 相邻节点最小边长
        cfg.minSpacingFactor = 0.8;         // 非相邻节点最小间距
        cfg.edgeLengthPenaltyWeight = 10.0; // 软约束惩罚权重（增大以惩罚不均匀边长）
        cfg.enableMinEdgeLength = true;     // 启用边长硬约束
        cfg.enableSpacing = true;           // 启用间距硬约束（防止站点重合）
        cfg.enablePointToEdgeDistance = true; // 启用点到边约束（防止站点贴边）
        optimizer.solve(cfg);

        std::filesystem::create_directories(std::filesystem::path(output).parent_path());
        optimizer.writeJson(output);

        std::cout << "Octilinear optimization finished.\nJSON: " << output << std::endl;
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << std::endl;
        return 1;
    }
    return 0;
}
