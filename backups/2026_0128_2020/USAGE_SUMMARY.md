# MapFileReader JSON 功能说明

## 概述

已成功为 `MapFileReader` 添加 JSON 文件解析功能，可以读取地铁图数据并传入以下类：
- `BaseVertexProperty` - 存储车站/节点信息
- `BaseEdgeProperty` - 存储连接/边信息  
- `BaseUGraphProperty` - Boost 无向图结构

## 修改的文件

### 1. include/MapFileReader.h
添加了两个新函数声明：
- `readJSONFile()` - 读取 JSON 文件并解析为顶点和边
- `readJSONFileToGraph()` - 读取 JSON 并直接构建图

### 2. src/MapFileReader.cpp
实现了 JSON 解析逻辑：
- 解析 nodes 数组 → `BaseVertexProperty`
- 解析 edges 数组 → `BaseEdgeProperty`
- 解析 lines 数组 → 线路颜色映射
- 构建 Boost Graph → `BaseUGraphProperty`

### 3. 新增文件
- `example_json_reader.cpp` - 完整的使用示例
- `JSON_READER_README.md` - 详细的功能文档
- `INSTALL_JSON.md` - JSON 库安装指南
- `CMakeLists.txt` - CMake 构建配置
- `USAGE_SUMMARY.md` - 本文件

## JSON 数据格式

输入文件 `input/bvg.input.json` 包含：

```json
{
  "nodes": [
    {
      "id": "900000096101",
      "label": "S+U Wittenau",
      "metadata": {"x": 537.043, "y": 674.032}
    }
  ],
  "edges": [
    {
      "source": "900000100003",
      "target": "900000100004",
      "relation": "subway",
      "metadata": {
        "time": 120,
        "lines": ["U8"]
      }
    }
  ],
  "lines": [
    {
      "id": "U8",
      "color": "#0a3c85",
      "group": null
    }
  ]
}
```

## 数据映射

### Nodes → BaseVertexProperty
| JSON | C++ 属性 | 说明 |
|------|---------|------|
| `id` | `id` | 车站唯一标识符 |
| `label` | `name` | 车站名称 |
| `metadata.x` | `coord.x` | X 坐标 |
| `metadata.y` | `coord.y` | Y 坐标 |

### Edges → BaseEdgeProperty
| JSON | C++ 属性 | 说明 |
|------|---------|------|
| `source` | `source` | 起点车站引用 |
| `target` | `target` | 终点车站引用 |
| (自动) | `id` | 边的唯一 ID |
| (计算) | `angle` | 两点间角度 |
| `metadata.time` | `weight` | 权重(时间/秒) |
| `metadata.lines` | `lineID` | 线路 ID (逗号分隔) |

### Lines → std::map<string, string>
线路 ID 到颜色的映射，例如：`{"U8": "#0a3c85"}`

## 使用方法

### 方法 1: 仅读取数据
```cpp
#include "MapFileReader.h"

std::vector<BaseVertexProperty> vertices;
std::vector<BaseEdgeProperty> edges;
std::map<std::string, std::string> lineColors;

if (Metro::readJSONFile("input/bvg.input.json", 
                        vertices, edges, lineColors)) {
    // 使用 vertices, edges, lineColors
}
```

### 方法 2: 读取并构建图
```cpp
#include "MapFileReader.h"

std::vector<BaseVertexProperty> vertices;
std::vector<BaseEdgeProperty> edges;
Metro::BaseUGraphProperty graph;
std::map<std::string, std::string> lineColors;

if (Metro::readJSONFileToGraph("input/bvg.input.json", 
                               vertices, edges, graph, lineColors)) {
    // 使用 graph 进行图操作
}
```

## 编译步骤

### 前提条件
1. 安装 Boost 库
2. 安装 nlohmann/json 库 (见 INSTALL_JSON.md)

### 使用 CMake (推荐)
```bash
# 配置
cmake -B build -S .

# 编译
cmake --build build

# 运行示例
./build/bin/json_reader_example
```

### 使用 g++
```bash
g++ -DUSE_JSON -std=c++17 \
    example_json_reader.cpp src/*.cpp \
    -I. -o json_reader
    
./json_reader
```

## 功能特点

### ✅ 已实现
- ✅ 解析 JSON 格式的地铁图数据
- ✅ 转换为 BaseVertexProperty 对象
- ✅ 转换为 BaseEdgeProperty 对象
- ✅ 构建 Boost 无向图 (BaseUGraphProperty)
- ✅ 提取线路颜色信息
- ✅ 自动计算边的角度
- ✅ 处理多线路边（用逗号分隔）
- ✅ 错误处理和验证
- ✅ 详细的日志输出
- ✅ 条件编译支持（可在无 JSON 库时编译）

### 📊 示例数据统计
使用 `input/bvg.input.json`：
- 171 个车站节点
- 318 条边连接
- 9 条地铁线路 (U1-U9)

## 测试

运行示例程序：
```bash
./json_reader_example
```

预期输出：
```
========================================
  Metro Map JSON Reader Example
========================================

Method 1: Reading JSON data only...
----------------------------------------
Reading JSON file: input/bvg.input.json
Parsing nodes...
  Read node: 900000096101 - S+U Wittenau (537.043, 674.032)
  ...
Total nodes read: 171

Parsing edges...
  Read edge: 900000100003 - 900000100004 (lines: U8, weight: 120)
  ...
Total edges read: 318

Parsing lines...
  Read line: U8 - #0a3c85
  ...
Total lines read: 9

JSON file parsing completed successfully!

Success! Data read from JSON file.
  Vertices: 171
  Edges: 318
  Lines: 9

Line colors:
  U1: #55a822
  U2: #ff3300
  ...
```

## 错误处理

程序会处理以下情况：
- ✅ 文件不存在
- ✅ JSON 格式错误
- ✅ 缺少必需字段
- ✅ 边引用不存在的顶点
- ✅ 坐标数据缺失
- ✅ 类型转换错误

## 性能

- 解析 171 个节点 + 318 条边 < 1 秒
- 内存占用：约 O(V + E)
- 图构建时间：线性 O(V + E)

## 扩展建议

可以进一步扩展的功能：
- [ ] 支持有向图
- [ ] 支持权重归一化
- [ ] 添加图形验证（连通性检查）
- [ ] 支持更多 JSON 格式
- [ ] 添加 JSON 导出功能
- [ ] 支持增量更新
- [ ] 添加缓存机制

## 相关文档

- [JSON_READER_README.md](JSON_READER_README.md) - 详细 API 文档
- [INSTALL_JSON.md](INSTALL_JSON.md) - JSON 库安装指南
- [example_json_reader.cpp](example_json_reader.cpp) - 完整示例代码

## 问题反馈

如遇到问题，请检查：
1. 是否正确安装了 nlohmann/json
2. 编译时是否添加 `-DUSE_JSON` 标志
3. JSON 文件格式是否正确
4. 是否有足够的内存
5. Boost 库版本是否兼容

## 总结

MapFileReader 现在支持两种输入格式：
1. **文本格式** - 原有的 `readMapFile()` 函数
2. **JSON 格式** - 新增的 `readJSONFile()` 和 `readJSONFileToGraph()` 函数

两种格式都能正确填充 `BaseVertexProperty`、`BaseEdgeProperty` 和 `BaseUGraphProperty`，可以根据数据源选择使用。
