#include <iostream>
#include "BaseSectionProperty.h"

namespace Metro {

    std::ostream& operator << ( std::ostream& stream, const BaseSectionProperty& obj) {
        stream << "Section ID: " << obj.id 
            << " " << obj.color << " "
            << obj.sourceID << " " << obj.targetID << " "
            << obj.direction.first << " " << obj.direction.second << " "
            << obj.valid << std::endl;
        return stream;
    }
    
    std::istream& operator >> ( std::istream& stream, BaseSectionProperty& obj) {
        return stream;
    }
    
} // namespace Metro