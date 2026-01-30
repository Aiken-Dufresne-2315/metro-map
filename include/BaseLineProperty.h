#ifndef _Metro_BaseLineProperty_H
#define _Metro_BaseLineProperty_H

#include <iostream>
#include <string>
#include <vector>

namespace Metro {

class BaseLineProperty {
private:

protected:
    std::string id;
    std::string color;
    std::string name;
    std::vector<unsigned int> stationIDs;
    bool valid;

public:
    // default constructor
    BaseLineProperty() : id(""), color("#000000"), name(""), valid(true) {}

    // parametric constructor
    BaseLineProperty(
        const std::string& _id,
        const std::string& _color,
        const std::string& _name = "",
        const std::vector<unsigned int>& _stationIDs = std::vector<unsigned int>(),
        bool _valid = true
    ) : id(_id), color(_color), name(_name), stationIDs(_stationIDs), valid(_valid) {}

    // copy constructor
    BaseLineProperty(const BaseLineProperty& other)
        : id(other.id), color(other.color), name(other.name),
          stationIDs(other.stationIDs), valid(other.valid) {}

    // destructor
    virtual ~BaseLineProperty() {}

    // getters
    const std::string& getID() const { return id; }
    const std::string& getColor() const { return color; }
    const std::string& getName() const { return name; }
    const std::vector<unsigned int>& getStationIDs() const { return stationIDs; }
    bool isValid() const { return valid; }

    // setters
    void setID(const std::string& _id) { id = _id; }
    void setColor(const std::string& _color) { color = _color; }
    void setName(const std::string& _name) { name = _name; }
    void setStationIDs(const std::vector<unsigned int>& _stationIDs) { stationIDs = _stationIDs; }
    void setValid(bool _valid) { valid = _valid; }

    // assignment operator
    BaseLineProperty& operator=(const BaseLineProperty& other) {
        if (this != &other) {
            this->id = other.id;
            this->color = other.color;
            this->name = other.name;
            this->stationIDs = other.stationIDs;
            this->valid = other.valid;
        }
        return *this;
    }

    // I/O functions
    friend std::ostream& operator<<(std::ostream& s, const BaseLineProperty&);
    friend std::istream& operator>>(std::istream& s, BaseLineProperty&);
};

} // namespace Metro

#endif // _Metro_BaseLineProperty_H
