#ifndef _Metro_BaseSectionProperty_H
#define _Metro_BaseSectionProperty_H

#include <iostream>
#include <string>
#include <vector>
#include "BaseEdgeProperty.h"

namespace Metro {

class BaseSectionProperty {
private:

protected:
    std::string id;
    std::string color;
    unsigned int sourceID;
    unsigned int targetID;
    std::string sourceIDStr;      // String version of source ID
    std::string targetIDStr;      // String version of target ID
    unsigned int vertexCount;
    std::pair<int, int> direction;
    std::vector<unsigned int> edgeIDs;
    std::vector<unsigned int> vertexIDs;
    std::vector<std::string> vertexIDStrs;  // String version of vertex IDs
    bool valid;

public:
    // parametric constructor (also serves as default constructor)
    BaseSectionProperty(
        const std::string& _id = "default",
        const std::string& _color = "0x000000",
        const unsigned int _sourceID = -1,
        const unsigned int _targetID = -1,
        const unsigned int _vertexCount = 0,
        const std::pair<int, int>& _direction = std::make_pair(0, 0),
        const std::vector<unsigned int>& _edgeIDs = std::vector<unsigned int>(),
        const std::vector<unsigned int>& _vertexIDs = std::vector<unsigned int>(),
        bool _valid = true
    ): id(_id), color(_color), sourceID(_sourceID), targetID(_targetID), vertexCount(_vertexCount), 
    direction(_direction), edgeIDs(_edgeIDs), vertexIDs(_vertexIDs), valid(_valid) {}

    // copy constructor
    BaseSectionProperty(const BaseSectionProperty& other)
        : id(other.id), color(other.color), sourceID(other.sourceID), targetID(other.targetID), 
          sourceIDStr(other.sourceIDStr), targetIDStr(other.targetIDStr),
          vertexCount(other.vertexCount), direction(other.direction),
          edgeIDs(other.edgeIDs), vertexIDs(other.vertexIDs), 
          vertexIDStrs(other.vertexIDStrs), valid(other.valid) {}

    // getters
    std::string getID()                             const { return id; }
    const std::string& getColor()                   const { return color; }
    unsigned int getSourceID()                      const { return sourceID; }
    unsigned int getTargetID()                      const { return targetID; }
    const std::string& getSourceIDStr()             const { return sourceIDStr; }
    const std::string& getTargetIDStr()             const { return targetIDStr; }
    unsigned int getVertexCount()                   const { return vertexCount; }
    const std::pair<int, int>& getDirection()       const { return direction; }
    const std::vector<unsigned int>& getEdgeIDs()   const { return edgeIDs; }
    const std::vector<unsigned int>& getVertexIDs() const { return vertexIDs; }
    const std::vector<std::string>& getVertexIDStrs() const { return vertexIDStrs; }
    bool isValid()                                  const { return valid; }

    // setters
    void setID(const std::string& _id)                              { id = _id; }
    void setColor(const std::string& _color)                        { color = _color; }
    void setSourceID(unsigned int _sourceID)                        { sourceID = _sourceID; }
    void setTargetID(unsigned int _targetID)                        { targetID = _targetID; }
    void setSourceID(const std::string& _sourceID)                  { sourceIDStr = _sourceID; }
    void setTargetID(const std::string& _targetID)                  { targetIDStr = _targetID; }
    void setVertexCount(unsigned int _vertexCount)                  { vertexCount = _vertexCount; }
    void setDirection(const std::pair<int, int>& _direction)        { direction = _direction; }
    void setEdgeIDs(const std::vector<unsigned int>& _edgeIDs)      { edgeIDs = _edgeIDs; }
    void setVertexIDs(const std::vector<unsigned int>& _vertexIDs)  { vertexIDs = _vertexIDs; }
    void setVertexIDs(const std::vector<std::string>& _vertexIDs)   { vertexIDStrs = _vertexIDs; }
    void setValid(bool _valid)                                      { valid = _valid; }  

    // assignment operator
    BaseSectionProperty& operator = (const BaseSectionProperty& other) {
        if (this != &other) {
            this->id = other.id;
            this->color = other.color;
            this->sourceID = other.sourceID;
            this->targetID = other.targetID;
            this->sourceIDStr = other.sourceIDStr;
            this->targetIDStr = other.targetIDStr;
            this->vertexCount = other.vertexCount;
            this->direction = other.direction;
            this->edgeIDs = other.edgeIDs;
            this->vertexIDs = other.vertexIDs;
            this->vertexIDStrs = other.vertexIDStrs;
            this->valid = other.valid;
        }
        return *this;
    }

    // initialization
    void _init() {
        id = "default";
        color = "0x000000";
        sourceID = -1;
        targetID = -1;
        sourceIDStr.clear();
        targetIDStr.clear();
        vertexCount = 0;
        direction = std::make_pair(0, 0);
        edgeIDs.clear();
        vertexIDs.clear();
        vertexIDStrs.clear();
        valid = true;
    }

    // I/O functions
    friend std::ostream& operator << ( std::ostream& s, const BaseSectionProperty&);
    friend std::istream& operator >> ( std::istream& s, BaseSectionProperty&);
};

} // namespace Metro

#endif // _Metro_BaseSectionProperty_H
