#include <filesystem>
#include <iostream>

#include "OctilinearOptimizer.h"

int main(int argc, char** argv) {
    using namespace Metro;
    std::string input = (argc >= 2) ? argv[1] : std::string("output/preprocessed.json");
    std::string output = (argc >= 3) ? argv[2] : std::string("output/octilinear_optimized.json");

    try {
        OctilinearOptimizer optimizer(input);
        OctilinearOptimizer::Config cfg;
        cfg.timeLimitSec = 60.0;          // 求解时间上限
        cfg.mipGap = 0.15;                // MIP gap
        cfg.neighborRadiusFactor = 1.2;   // 减少邻接范围以减少约束数量
        cfg.enableSeparation = false;     // 禁用角度差约束 (避免约束爆炸)
        cfg.enableCircularOrder = false;  // 禁用循环顺序约束
        cfg.enableSpacing = true;         // 保留间隔约束 (但邻接数量较少)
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
