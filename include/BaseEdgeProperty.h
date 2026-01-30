#ifndef _Metro_BaseEdgeProperty_H
#define _Metro_BaseEdgeProperty_H

//------------------------------------------------------------------------------
// Including Header Files
//------------------------------------------------------------------------------

#include <iostream>
#include <string>
#include <vector>
#include <functional>  // for std::reference_wrapper

#include "BaseVertexProperty.h"

//------------------------------------------------------------------------------
// Defining Macros
//------------------------------------------------------------------------------

namespace Metro {

    //------------------------------------------------------------------------------
    // Defining Classes
    //------------------------------------------------------------------------------
    class  BaseEdgeProperty {

    private:
        // static null vertex for default constructor
        static BaseVertexProperty& getNullVertex();

    protected:
        std::reference_wrapper<BaseVertexProperty>  source;
        std::reference_wrapper<BaseVertexProperty>  target;
        unsigned int                                id;
        double                                      angle;
        double                                      weight;
        bool                                        visited;
        unsigned int                                visitedTimes;
        bool                                        oriented2H;
        bool                                        oriented2V;
        std::string                                 lineID;

        //------------------------------------------------------------------------------
        // Special functions
        //------------------------------------------------------------------------------
        void _init( void );

    public:
        //------------------------------------------------------------------------------
        // Constructors & Destructors
        //------------------------------------------------------------------------------
        // default constructor - initialize with null vertices  
        BaseEdgeProperty( void );

        // para_constructor
        BaseEdgeProperty(
            BaseVertexProperty& _s, 
            BaseVertexProperty& _t,
            unsigned int _i, 
            double _a,
            double _w = 1,
            bool _v = false,
            unsigned int _vT = 0,
            bool _oriented2H = false,
            bool _oriented2V = false,
            std::string _lineID = ""
        ): source(_s), target(_t), id(_i), angle(_a), weight(_w), visited(_v), visitedTimes(_vT), 
           oriented2H(_oriented2H), oriented2V(_oriented2V), lineID(_lineID) {}

        // copy constructor
        BaseEdgeProperty( 
            const BaseEdgeProperty& e 
        ): source(e.source), target(e.target), 
        id(e.id), angle(e.angle), weight(e.weight), 
        visited(e.visited), visitedTimes(e.visitedTimes),
        oriented2H(e.oriented2H), oriented2V(e.oriented2V), lineID(e.lineID) {}

        // destructor
        virtual ~BaseEdgeProperty( void ) {}

        //------------------------------------------------------------------------------
        // Reference to elements
        //------------------------------------------------------------------------------
        BaseVertexProperty& Source()            const { return this->source.get(); }
        BaseVertexProperty& Target()            const { return this->target.get(); }
        unsigned int        ID()                const { return this->id; }
        double              Angle()             const { return this->angle; }
        double              Weight()            const { return this->weight; }
        bool                Visited()           const { return this->visited; }
        unsigned int        VisitNum()          const { return this->visitedTimes; }
        bool                Oriented2H()        const { return this->oriented2H; }
        bool                Oriented2V()        const { return this->oriented2V; }
        const std::string&  LineID()            const { return this->lineID; }

        //------------------------------------------------------------------------------
        // Assignment operators
        //------------------------------------------------------------------------------

        BaseEdgeProperty& operator=(const BaseEdgeProperty& other) {
            if (this != &other) {
                this->source = other.source;
                this->target = other.target; 
                this->id = other.id;
                this->angle = other.angle;
                this->weight = other.weight;
                this->visited = other.visited;
                this->visitedTimes = other.visitedTimes;
                this->oriented2H = other.oriented2H;
                this->oriented2V = other.oriented2V;
                this->lineID = other.lineID;
            }
            return *this;
        }

        //------------------------------------------------------------------------------
        // Setters
        //------------------------------------------------------------------------------

        void setID(unsigned int _id)                    { this->id = _id; }
        void setAngle(double _angle)                    { this->angle = _angle; }
        void setWeight(double _weight)                  { this->weight = _weight; }
        void setVisited(bool _visited)                  { this->visited = _visited; }
        void setVisitNum(unsigned int _visitedTimes)    { this->visitedTimes = _visitedTimes; }
        void setOriented2H(bool _oriented2H)            { this->oriented2H = _oriented2H; }
        void setOriented2V(bool _oriented2V)            { this->oriented2V = _oriented2V; }
        void setLineID(const std::string& _lineID)      { this->lineID = _lineID; }
        
        // rebind vertices
        void setSource(BaseVertexProperty& newSource) { this->source = newSource; }
        void setTarget(BaseVertexProperty& newTarget) { this->target = newTarget; }
        
        // check if the edge is valid
        // !!! I don't know why.
        bool isValid() const { 
            return &source.get() != &getNullVertex() && &target.get() != &getNullVertex(); 
        }

        //------------------------------------------------------------------------------
        // Special functions
        //------------------------------------------------------------------------------

        void init( void ) { _init(); }

        //------------------------------------------------------------------------------
        // Friend functions
        //------------------------------------------------------------------------------

        //------------------------------------------------------------------------------
        // I/O functions
        //------------------------------------------------------------------------------
        // output
        friend std::ostream& operator << ( std::ostream& s, const BaseEdgeProperty& v );
        // input
        friend std::istream& operator >> ( std::istream& s, BaseEdgeProperty& v );
        // class name
        virtual const char * className( void ) const { return "BaseEdgeProperty"; }
    };

} // namespace Metro

#endif
