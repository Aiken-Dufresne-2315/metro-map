//------------------------------------------------------------------------------
// MapFileReader.h - the header file of the map file reader
//------------------------------------------------------------------------------

#ifndef _Metro_MapFileReader_H
#define _Metro_MapFileReader_H

#include <vector>
#include <string>
#include <utility>
#include <map>
#include <unordered_map>
#include "BaseVertexProperty.h"
#include "BaseEdgeProperty.h"
#include "BaseUGraphProperty.h"
#include "BaseLineProperty.h"

namespace Metro {

    double calculateAngle(const BaseVertexProperty& source, const BaseVertexProperty& target);

    std::string trim(const std::string& str);

    // Helper function to create vertex ID to index mapping
    std::map<unsigned int, int> createVertexID2Index(const std::vector<BaseVertexProperty>& vertexList);

    bool parseVertex(const std::string& line, BaseVertexProperty& vertex);

    bool parseEdge(
        const std::string& line, 
        const std::vector<BaseVertexProperty>& vertices,
        const std::map<unsigned int, int>& vertexIndexMap,
        BaseEdgeProperty& edge);

    // Basic file reading functions
    bool readMapFile(
        const std::string& filename, 
        std::vector<BaseVertexProperty>& vertices, 
        std::vector<BaseEdgeProperty>& edges);

    bool validateEdges(
        const std::vector<BaseVertexProperty>& vertices, 
        const std::vector<BaseEdgeProperty>& edges);

    bool buildGraph(
        const std::vector<BaseVertexProperty>& vertices, 
        const std::vector<BaseEdgeProperty>& edges,
        BaseUGraphProperty& graph);

    void printStatistics(
        const std::vector<BaseVertexProperty>& vertices, 
        const std::vector<BaseEdgeProperty>& edges);

    // Build global vertex ID to descriptor mapping
    void buildVertexMapping(const BaseUGraphProperty& graph);

    // Graph building functions
    bool readMapFileToGraph(const std::string& filename, std::vector<BaseVertexProperty>& vertices, std::vector<BaseEdgeProperty>& edges, BaseUGraphProperty& graph);
    
    // JSON parsing functions
    bool readJSONFile(
        const std::string& filename, 
        std::vector<BaseVertexProperty>& vertices, 
        std::vector<BaseEdgeProperty>& edges,
        std::map<std::string, std::string>& lineColors);

    // Accessors for the last JSON ID mapping (string ID <-> internal UID) built by readJSONFile
    const std::unordered_map<std::string, unsigned int>& getLastStrID2UID();
    const std::vector<std::string>& getLastUID2StrID();
    
    bool readJSONFileToGraph(
        const std::string& filename, 
        std::vector<BaseVertexProperty>& vertices, 
        std::vector<BaseEdgeProperty>& edges, 
        BaseUGraphProperty& graph,
        std::map<std::string, std::string>& lineColors);
        
} // namespace Metro

#endif // _Metro_MapFileReader_H
