# Metro Map JSON Reader

## 概述

已为 MapFileReader 添加 JSON 文件解析功能，可以读取 `bvg.input.json` 格式的地铁图数据，并将信息传递到 `BaseVertexProperty`、`BaseEdgeProperty` 和 `BaseUGraphProperty` 中。

## JSON 文件格式

JSON 文件包含三个主要部分：

### 1. nodes (节点/车站)
```json
{
  "id": "900000096101",           // 车站唯一ID
  "label": "S+U Wittenau",         // 车站名称
  "metadata": {
    "x": 537.043,                  // X坐标
    "y": 674.032                   // Y坐标
  }
}
```

### 2. edges (边/线路连接)
```json
{
  "source": "900000100003",        // 起点车站ID
  "target": "900000100004",        // 终点车站ID
  "relation": "subway",            // 关系类型
  "metadata": {
    "time": 120,                   // 行驶时间（秒）
    "lines": ["U8"]                // 途经线路
  }
}
```

### 3. lines (线路信息)
```json
{
  "id": "U8",                      // 线路ID
  "color": "#0a3c85",              // 线路颜色
  "group": null                    // 分组信息
}
```

## 新增的功能

### 1. readJSONFile
读取 JSON 文件并解析为顶点、边和线路颜色信息。

**函数签名：**
```cpp
bool readJSONFile(
    const std::string& filename, 
    std::vector<BaseVertexProperty>& vertices, 
    std::vector<BaseEdgeProperty>& edges,
    std::map<std::string, std::string>& lineColors);
```

**参数：**
- `filename`: JSON 文件路径
- `vertices`: 输出参数，存储解析的顶点
- `edges`: 输出参数，存储解析的边
- `lineColors`: 输出参数，存储线路ID到颜色的映射

**返回值：**
- `true`: 解析成功
- `false`: 解析失败

### 2. readJSONFileToGraph
读取 JSON 文件并直接构建 Boost Graph。

**函数签名：**
```cpp
bool readJSONFileToGraph(
    const std::string& filename, 
    std::vector<BaseVertexProperty>& vertices, 
    std::vector<BaseEdgeProperty>& edges, 
    BaseUGraphProperty& graph,
    std::map<std::string, std::string>& lineColors);
```

**参数：**
- `filename`: JSON 文件路径
- `vertices`: 输出参数，存储解析的顶点
- `edges`: 输出参数，存储解析的边
- `graph`: 输出参数，构建的图对象
- `lineColors`: 输出参数，存储线路ID到颜色的映射

**返回值：**
- `true`: 解析并构建图成功
- `false`: 失败

## 数据映射关系

### JSON → BaseVertexProperty
| JSON 字段 | BaseVertexProperty 属性 |
|----------|------------------------|
| nodes[].id | id |
| nodes[].label | name |
| nodes[].metadata.x | coord.x |
| nodes[].metadata.y | coord.y |

### JSON → BaseEdgeProperty
| JSON 字段 | BaseEdgeProperty 属性 |
|----------|------------------------|
| edges[].source | source (引用) |
| edges[].target | target (引用) |
| 自动生成 | id (边的唯一ID) |
| 自动计算 | angle (两点间角度) |
| edges[].metadata.time | weight |
| edges[].metadata.lines | lineID (以逗号分隔) |

### JSON → BaseUGraphProperty
通过 Boost Graph Library 构建无向图，顶点和边的属性分别来自 BaseVertexProperty 和 BaseEdgeProperty。

## 使用示例

### 示例 1: 仅读取 JSON 数据
```cpp
#include "MapFileReader.h"

int main() {
    using namespace Metro;
    
    std::vector<BaseVertexProperty> vertices;
    std::vector<BaseEdgeProperty> edges;
    std::map<std::string, std::string> lineColors;
    
    if (readJSONFile("input/bvg.input.json", vertices, edges, lineColors)) {
        std::cout << "Vertices: " << vertices.size() << std::endl;
        std::cout << "Edges: " << edges.size() << std::endl;
        
        // 访问顶点数据
        for (const auto& v : vertices) {
            std::cout << v.getID() << ": " << v.getName() << std::endl;
        }
        
        // 访问线路颜色
        for (const auto& line : lineColors) {
            std::cout << line.first << " -> " << line.second << std::endl;
        }
    }
    
    return 0;
}
```

### 示例 2: 读取并构建图
```cpp
#include "MapFileReader.h"

int main() {
    using namespace Metro;
    
    std::vector<BaseVertexProperty> vertices;
    std::vector<BaseEdgeProperty> edges;
    BaseUGraphProperty graph;
    std::map<std::string, std::string> lineColors;
    
    if (readJSONFileToGraph("input/bvg.input.json", 
                           vertices, edges, graph, lineColors)) {
        std::cout << "Graph vertices: " << boost::num_vertices(graph) << std::endl;
        std::cout << "Graph edges: " << boost::num_edges(graph) << std::endl;
        
        // 遍历图的顶点
        auto vp = boost::vertices(graph);
        for (auto vi = vp.first; vi != vp.second; ++vi) {
            const BaseVertexProperty& v = graph[*vi];
            std::cout << "Station: " << v.getName() << std::endl;
        }
        
        // 遍历图的边
        auto ep = boost::edges(graph);
        for (auto ei = ep.first; ei != ep.second; ++ei) {
            const BaseEdgeProperty& e = graph[*ei];
            std::cout << "Connection: " << e.Source().getID() 
                     << " -> " << e.Target().getID() << std::endl;
        }
    }
    
    return 0;
}
```

## 依赖项

### nlohmann/json
代码使用 nlohmann/json 库进行 JSON 解析。这是一个流行的 C++ JSON 库（header-only）。

**安装方法：**

#### 方法 1: 使用 vcpkg (推荐)
```bash
vcpkg install nlohmann-json
```

#### 方法 2: 手动下载
从 [GitHub](https://github.com/nlohmann/json) 下载 `json.hpp` 文件，放到 include 目录。

#### 方法 3: CMake FetchContent
```cmake
include(FetchContent)
FetchContent_Declare(
  json
  URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
)
FetchContent_MakeAvailable(json)
```

### Boost Graph Library
需要 Boost 库（已在项目中使用）。

## 编译

### 使用 g++
```bash
g++ -std=c++17 example_json_reader.cpp \
    src/MapFileReader.cpp \
    src/BaseVertexProperty.cpp \
    src/BaseEdgeProperty.cpp \
    src/BaseUGraphProperty.cpp \
    src/Coord2.cpp \
    -I. -o json_reader_example
```

### 使用 CMake
在 CMakeLists.txt 中添加：
```cmake
find_package(nlohmann_json REQUIRED)
target_link_libraries(your_target PRIVATE nlohmann_json::nlohmann_json)
```

## 注意事项

1. **ID 类型转换**: JSON 中的节点 ID 是字符串，代码会将其转换为 `unsigned int`。确保 ID 可以转换为数字。

2. **线路信息**: 每条边可能属于多条线路，这些线路 ID 会以逗号分隔的字符串存储在 `BaseEdgeProperty::lineID` 中。

3. **权重**: 边的权重 (weight) 使用 `metadata.time` 字段（单位：秒）。

4. **角度**: 边的角度会根据起点和终点坐标自动计算。

5. **错误处理**: 函数会输出详细的错误和警告信息到 `std::cerr`。

## 测试数据

项目包含的 `input/bvg.input.json` 文件是柏林地铁 (BVG) 的示例数据，包含：
- 171 个车站节点
- 多条地铁线路 (U1-U9)
- 车站间的连接关系和时间

## 完整示例程序

运行 `example_json_reader.cpp` 可以看到完整的使用示例。
