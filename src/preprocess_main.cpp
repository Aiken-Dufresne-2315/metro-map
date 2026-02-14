#include <iostream>
#include <string>
#include <filesystem>

#include "Degree2Preprocessor.h"

// Get project root directory (where input/ and output/ folders are)
std::filesystem::path getProjectRoot() {
    std::filesystem::path current = std::filesystem::current_path();
    
    // If we're in build/, go up one level
    if (current.filename() == "build") {
        current = current.parent_path();
    }
    
    if (std::filesystem::exists(current / "input") || std::filesystem::exists(current / "output")) {
        return current;
    }
    
    return std::filesystem::current_path();
}

void printUsage(const char* prog) {
    std::cout << "Usage: " << prog << " <input.json> [output.json] [tolerance%] [minEdges]" << std::endl;
    std::cout << "  input.json   - Input metro network JSON file" << std::endl;
    std::cout << "  output.json  - Output file (default: <project>/output/preprocessed.json)" << std::endl;
    std::cout << "  tolerance%   - Douglas-Peucker tolerance as percentage (default: 3)" << std::endl;
    std::cout << "  minEdges     - Minimum edges per section (default: 1)" << std::endl;
    std::cout << std::endl;
    std::cout << "Example: " << prog << " input/bvg.input.json output/preprocessed.json 5 3" << std::endl;
}

int main(int argc, char* argv[]) {
    std::cout << "=== Metro Map Degree-2 Preprocessor ===" << std::endl;

    if (argc < 2) {
        printUsage(argv[0]);
        return 1;
    }

    std::filesystem::path projectRoot = getProjectRoot();
    std::string defaultOutput = (projectRoot / "output" / "preprocessed.json").string();

    std::string inputPath = argv[1];
    std::string outputPath = (argc >= 3) ? argv[2] : defaultOutput;
    double tolerancePercent = (argc >= 4) ? std::stod(argv[3]) / 100.0 : 0.03;
    int minSectionEdges = (argc >= 5) ? std::stoi(argv[4]) : 1;
    
    // Generate endpoints-only output path
    std::filesystem::path outPath(outputPath);
    std::string endpointsPath = (outPath.parent_path() / (outPath.stem().string() + "_endpoints" + outPath.extension().string())).string();

    // Ensure output directory exists
    std::filesystem::path outDir = std::filesystem::path(outputPath).parent_path();
    if (!outDir.empty()) {
        std::filesystem::create_directories(outDir);
    }

    std::cout << "Input:       " << inputPath << std::endl;
    std::cout << "Output:      " << outputPath << std::endl;
    std::cout << "Tolerance:   " << (tolerancePercent * 100) << "%" << std::endl;
    std::cout << "Min Edges:   " << minSectionEdges << std::endl;
    std::cout << std::endl;

    try {
        Metro::Degree2Preprocessor preprocessor(inputPath);

        Metro::Degree2Preprocessor::Config cfg;
        cfg.tolerancePercent = tolerancePercent;
        cfg.minSectionEdges = minSectionEdges;

        auto result = preprocessor.process(cfg);

        // Write full output with interpolated vertices
        preprocessor.writeJson(outputPath, result);
        
        // Write endpoints-only output (no internal interpolated vertices)
        preprocessor.writeJsonEndpointsOnly(endpointsPath, result);

        std::cout << std::endl;
        std::cout << "=== Preprocessing Complete ===" << std::endl;
        std::cout << "Sections created: " << result.sections.size() << std::endl;
        std::cout << "Full output:      " << outputPath << std::endl;
        std::cout << "Endpoints only:   " << endpointsPath << std::endl;

    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }

    return 0;
}
