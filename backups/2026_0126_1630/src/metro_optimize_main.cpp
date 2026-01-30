#include <filesystem>
#include <iostream>

#include "LayoutOptimizer.h"

int main(int argc, char** argv) {
    using namespace Metro;
    std::string input = (argc >= 2) ? argv[1] : std::string("input/bvg.input.json");
    std::string outJson = (argc >= 3) ? argv[2] : std::string("output/optimized.json");

    try {
        OptimizeConfig cfg;
        // Reduce diagonal penalty to encourage more diverse edge directions
        cfg.w.disp = 1.0;    // Displacement penalty
        cfg.w.bend = 0.6;    // Bend penalty
        
        LayoutOptimizer opt(input);
        opt.solve(cfg);

        std::filesystem::create_directories(std::filesystem::path(outJson).parent_path());

        opt.writeJson(outJson);

        std::cout << "Optimization finished.\nJSON: " << outJson << std::endl;
        std::cout << "Run 'python visualize_json.py " << outJson << "' to generate SVG visualization." << std::endl;
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << std::endl;
        return 1;
    }
    return 0;
}
