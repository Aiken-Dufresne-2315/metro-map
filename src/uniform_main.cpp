#include <filesystem>
#include <iostream>

#include "UniformOptimizer.h"

std::filesystem::path getProjectRoot() {
    std::filesystem::path current = std::filesystem::current_path();
    if (current.filename() == "build")
        current = current.parent_path();
    if (std::filesystem::exists(current / "input") || std::filesystem::exists(current / "output"))
        return current;
    return std::filesystem::current_path();
}

int main(int argc, char** argv) {
    using namespace Metro;

    std::filesystem::path projectRoot = getProjectRoot();
    std::string defaultInput  = (projectRoot / "output" / "octilinear_optimized.json").string();
    std::string defaultOutput = (projectRoot / "output" / "uniform_optimized.json").string();

    std::string input  = (argc >= 2) ? argv[1] : defaultInput;
    std::string output = (argc >= 3) ? argv[2] : defaultOutput;

    try {
        UniformOptimizer optimizer(input);
        UniformOptimizer::Config cfg;
        cfg.uniformityWeight   = 10.0;
        cfg.displacementWeight = 1.0;
        cfg.minEdgeLengthFactor = 0.5;
        cfg.timeLimitSec       = 60.0;
        cfg.allowCrossBend     = true;

        optimizer.solve(cfg);

        std::filesystem::create_directories(std::filesystem::path(output).parent_path());
        optimizer.writeJson(output);

        std::cout << "\nUniform spacing optimization finished.\nJSON: " << output << std::endl;
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << std::endl;
        return 1;
    }
    return 0;
}
