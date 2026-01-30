// Example program demonstrating JSON file reading for metro map data
// This example shows how to use the new JSON parsing functions

#include <iostream>
#include <vector>
#include <map>
#include "include/BaseVertexProperty.h"
#include "include/BaseEdgeProperty.h"
#include "include/BaseUGraphProperty.h"
#include "include/MapFileReader.h"

int main() {
    using namespace Metro;
    
    // Storage for parsed data
    std::vector<BaseVertexProperty> vertices;
    std::vector<BaseEdgeProperty> edges;
    BaseUGraphProperty graph;
    std::map<std::string, std::string> lineColors;
    
    // Read JSON file
    std::string jsonFile = "input/bvg.input.json";
    
    std::cout << "========================================" << std::endl;
    std::cout << "  Metro Map JSON Reader Example" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << std::endl;
    
    // Method 1: Read JSON and get vertices/edges without building graph
    std::cout << "Method 1: Reading JSON data only..." << std::endl;
    std::cout << "----------------------------------------" << std::endl;
    if (readJSONFile(jsonFile, vertices, edges, lineColors)) {
        std::cout << "\nSuccess! Data read from JSON file." << std::endl;
        std::cout << "  Vertices: " << vertices.size() << std::endl;
        std::cout << "  Edges: " << edges.size() << std::endl;
        std::cout << "  Lines: " << lineColors.size() << std::endl;
        
        // Display some line colors
        std::cout << "\nLine colors:" << std::endl;
        for (const auto& pair : lineColors) {
            std::cout << "  " << pair.first << ": " << pair.second << std::endl;
        }
    } else {
        std::cerr << "Failed to read JSON file!" << std::endl;
        return 1;
    }
    
    std::cout << "\n========================================" << std::endl;
    
    // Clear data for method 2
    vertices.clear();
    edges.clear();
    lineColors.clear();
    
    // Method 2: Read JSON and build graph directly
    std::cout << "\nMethod 2: Reading JSON and building graph..." << std::endl;
    std::cout << "----------------------------------------" << std::endl;
    if (readJSONFileToGraph(jsonFile, vertices, edges, graph, lineColors)) {
        std::cout << "\nSuccess! Graph built from JSON file." << std::endl;
        std::cout << "  Graph vertices: " << boost::num_vertices(graph) << std::endl;
        std::cout << "  Graph edges: " << boost::num_edges(graph) << std::endl;
        
        // Access a few vertices from the graph
        std::cout << "\nSample vertices from graph:" << std::endl;
        auto vp = boost::vertices(graph);
        int count = 0;
        for (auto vi = vp.first; vi != vp.second && count < 5; ++vi, ++count) {
            const BaseVertexProperty& v = graph[*vi];
            std::cout << "  ID " << v.getID() << ": " << v.getName() 
                     << " at (" << v.getCoord().x() << ", " << v.getCoord().y() << ")" << std::endl;
        }
        
        // Access a few edges from the graph
        std::cout << "\nSample edges from graph:" << std::endl;
        auto ep = boost::edges(graph);
        count = 0;
        for (auto ei = ep.first; ei != ep.second && count < 5; ++ei, ++count) {
            const BaseEdgeProperty& e = graph[*ei];
            std::cout << "  Edge " << e.ID() << ": " 
                     << e.Source().getID() << " -> " << e.Target().getID()
                     << " (lines: " << e.LineID() << ")" << std::endl;
        }
    } else {
        std::cerr << "Failed to build graph from JSON file!" << std::endl;
        return 1;
    }
    
    std::cout << "\n========================================" << std::endl;
    std::cout << "Example completed successfully!" << std::endl;
    std::cout << "========================================" << std::endl;
    
    return 0;
}
