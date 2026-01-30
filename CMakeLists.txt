cmake_minimum_required(VERSION 3.15)
project(MetroMap VERSION 1.0 LANGUAGES CXX)

# 设置 C++ 标准
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 设置输出目录
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# 查找/设置 Boost（仅需要头文件）
set(BOOST_INCLUDE_DIR "" CACHE PATH "Path to Boost include directory (folder containing boost headers)")

# 尝试常见 vcpkg 路径
if(NOT BOOST_INCLUDE_DIR)
    set(_VCPKG_USER "$ENV{USERPROFILE}")
    set(_BOOST_TRY1 "${_VCPKG_USER}/vcpkg/installed/x64-windows/include")
    set(_BOOST_TRY2 "${_VCPKG_USER}/vcpkg/packages/boost_x64-windows/include")
    if(EXISTS "${_BOOST_TRY1}/boost/graph/adjacency_list.hpp")
        set(BOOST_INCLUDE_DIR "${_BOOST_TRY1}")
    elseif(EXISTS "${_BOOST_TRY2}/boost/graph/adjacency_list.hpp")
        set(BOOST_INCLUDE_DIR "${_BOOST_TRY2}")
    endif()
endif()

if(BOOST_INCLUDE_DIR)
    message(STATUS "Using Boost headers from: ${BOOST_INCLUDE_DIR}")
else()
    message(WARNING "Boost headers not found. Install via vcpkg: vcpkg install boost-graph")
endif()

# 查找 nlohmann/json (可选)
find_package(nlohmann_json QUIET)
set(HAS_JSON FALSE)
option(ENABLE_JSON "Enable JSON parsing via nlohmann_json" ON)
set(NLOHMANN_JSON_INCLUDE_DIR "" CACHE PATH "Path to nlohmann/json include directory (folder containing nlohmann/json.hpp)")

if(nlohmann_json_FOUND AND ENABLE_JSON)
    message(STATUS "nlohmann_json found - JSON support enabled")
    set(HAS_JSON TRUE)
elseif(ENABLE_JSON)
    # Fallback: user-provided include path
    if(NLOHMANN_JSON_INCLUDE_DIR AND EXISTS "${NLOHMANN_JSON_INCLUDE_DIR}/nlohmann/json.hpp")
        message(STATUS "Using nlohmann/json from: ${NLOHMANN_JSON_INCLUDE_DIR}")
        set(HAS_JSON TRUE)
    else()
        # Try common vcpkg paths
        set(_VCPKG_USER "$ENV{USERPROFILE}")
        set(_TRY1 "${_VCPKG_USER}/vcpkg/installed/x64-windows/include")
        set(_TRY2 "${_VCPKG_USER}/vcpkg/packages/nlohmann-json_x64-windows/include")
        if(EXISTS "${_TRY1}/nlohmann/json.hpp")
            set(NLOHMANN_JSON_INCLUDE_DIR "${_TRY1}")
            message(STATUS "Found nlohmann/json in: ${_TRY1}")
            set(HAS_JSON TRUE)
        elseif(EXISTS "${_TRY2}/nlohmann/json.hpp")
            set(NLOHMANN_JSON_INCLUDE_DIR "${_TRY2}")
            message(STATUS "Found nlohmann/json in: ${_TRY2}")
            set(HAS_JSON TRUE)
        else()
            message(STATUS "nlohmann_json not found - JSON support disabled")
            message(STATUS "Set NLOHMANN_JSON_INCLUDE_DIR to your json.hpp folder or use vcpkg toolchain")
        endif()
    endif()
endif()

# 源文件
set(SOURCES
    src/BaseVertexProperty.cpp
    src/BaseEdgeProperty.cpp
    src/BaseUGraphProperty.cpp
    src/BaseGraphProperty.cpp
    src/BaseLineProperty.cpp
    src/BaseSectionProperty.cpp
    src/Coord2.cpp
    src/Commons.cpp
    src/MapFileReader.cpp
    src/LayoutOptimizer.cpp
    src/Degree2Preprocessor.cpp
    src/OctilinearOptimizer.cpp
)

# 头文件
set(HEADERS
    include/BaseVertexProperty.h
    include/BaseEdgeProperty.h
    include/BaseUGraphProperty.h
    include/BaseGraphProperty.h
    include/BaseLineProperty.h
    include/BaseSectionProperty.h
    include/Coord2.h
    include/Commons.h
    include/MapFileReader.h
    include/LayoutOptimizer.h
    include/Degree2Preprocessor.h
    include/OctilinearOptimizer.h
)

# 创建库
add_library(metromap_lib STATIC ${SOURCES} ${HEADERS})
target_include_directories(metromap_lib PUBLIC 
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
if(BOOST_INCLUDE_DIR)
    target_include_directories(metromap_lib PUBLIC ${BOOST_INCLUDE_DIR})
endif()

# Gurobi (optional, needed for optimization)
set(GUROBI_ROOT "$ENV{GUROBI_HOME}" CACHE PATH "Path to Gurobi root")
if(NOT GUROBI_ROOT AND EXISTS "C:/gurobi1203/win64")
    set(GUROBI_ROOT "C:/gurobi1203/win64")
endif()

set(GUROBI_INCLUDE_DIR "${GUROBI_ROOT}/include")
set(GUROBI_LIB_DIR "${GUROBI_ROOT}/lib")
set(GUROBI_FOUND FALSE)
if(EXISTS "${GUROBI_INCLUDE_DIR}" AND EXISTS "${GUROBI_LIB_DIR}")
    set(GUROBI_FOUND TRUE)
    message(STATUS "Gurobi root: ${GUROBI_ROOT}")
    target_include_directories(metromap_lib PUBLIC ${GUROBI_INCLUDE_DIR})
    target_link_directories(metromap_lib PUBLIC ${GUROBI_LIB_DIR})
    # Try common C++ lib names (VS2022/2019 fallback)
    find_library(GUROBI_CPP_LIB NAMES gurobi_c++md2022 gurobi_c++md2019 gurobi_c++md PATHS ${GUROBI_LIB_DIR})
    if(NOT GUROBI_CPP_LIB)
        file(GLOB _GUROBI_CPP_GLOB "${GUROBI_LIB_DIR}/gurobi_c++*.lib")
        list(GET _GUROBI_CPP_GLOB 0 GUROBI_CPP_LIB)
    endif()
    if(NOT GUROBI_CPP_LIB)
        message(FATAL_ERROR "gurobi_c++*.lib not found in ${GUROBI_LIB_DIR}; set GUROBI_CPP_LIB manually")
    endif()

    find_library(GUROBI_CORE_LIB NAMES gurobi120 PATHS ${GUROBI_LIB_DIR})
    if(NOT GUROBI_CORE_LIB)
        file(GLOB _GUROBI_CORE_GLOB "${GUROBI_LIB_DIR}/gurobi*.lib")
        list(FILTER _GUROBI_CORE_GLOB EXCLUDE REGEX "gurobi_c\+\+.*")
        list(GET _GUROBI_CORE_GLOB 0 GUROBI_CORE_LIB)
    endif()
    if(NOT GUROBI_CORE_LIB)
        message(FATAL_ERROR "gurobi*.lib not found in ${GUROBI_LIB_DIR}; set GUROBI_CORE_LIB manually")
    endif()

    target_link_libraries(metromap_lib PUBLIC ${GUROBI_CPP_LIB} ${GUROBI_CORE_LIB})
else()
    message(WARNING "Gurobi not found; LayoutOptimizer will not build")
endif()

if(HAS_JSON)
    # Link via find_package if available, else add include dir
    if(nlohmann_json_FOUND)
        target_link_libraries(metromap_lib PUBLIC nlohmann_json::nlohmann_json)
    endif()
    if(NLOHMANN_JSON_INCLUDE_DIR)
        target_include_directories(metromap_lib PUBLIC ${NLOHMANN_JSON_INCLUDE_DIR})
    endif()
    target_compile_definitions(metromap_lib PUBLIC USE_JSON)
endif()

# JSON Reader 示例程序 (仅在有 JSON 支持时编译)
if(HAS_JSON)
    add_executable(json_reader_example example_json_reader.cpp)
    target_link_libraries(json_reader_example PRIVATE metromap_lib)
    target_include_directories(json_reader_example PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    if(NLOHMANN_JSON_INCLUDE_DIR)
        target_include_directories(json_reader_example PRIVATE ${NLOHMANN_JSON_INCLUDE_DIR})
    endif()
    
    message(STATUS "JSON reader example will be built")
else()
    message(STATUS "Skipping JSON reader example (nlohmann_json not found)")
endif()

# Optimization executable (Gurobi libs inherited from metromap_lib)
if(GUROBI_FOUND)
    add_executable(metro_optimize src/metro_optimize_main.cpp)
    target_link_libraries(metro_optimize PRIVATE metromap_lib)
    message(STATUS "metro_optimize will be built with Gurobi")

    add_executable(metro_octilinear src/octilinear_main.cpp)
    target_link_libraries(metro_octilinear PRIVATE metromap_lib)
    message(STATUS "metro_octilinear will be built with Gurobi")
else()
    message(WARNING "Gurobi not found; metro_optimize will not be built")
endif()

# Degree-2 Preprocessor executable (no Gurobi required)
if(HAS_JSON)
    add_executable(metro_preprocess src/preprocess_main.cpp)
    target_link_libraries(metro_preprocess PRIVATE metromap_lib)
    message(STATUS "metro_preprocess will be built")
endif()

# 安装规则
install(TARGETS metromap_lib
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib
    RUNTIME DESTINATION bin
)

install(FILES ${HEADERS} DESTINATION include/metromap)

if(HAS_JSON)
    install(TARGETS json_reader_example DESTINATION bin)
endif()

# 打印配置摘要
message(STATUS "")
message(STATUS "MetroMap Configuration Summary")
message(STATUS "==============================")
message(STATUS "C++ Standard: ${CMAKE_CXX_STANDARD}")
message(STATUS "Build Type: ${CMAKE_BUILD_TYPE}")
message(STATUS "Boost Version: ${Boost_VERSION}")
message(STATUS "JSON Support: ${HAS_JSON}")
message(STATUS "")
