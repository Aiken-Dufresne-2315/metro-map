# 安装 nlohmann/json 库指南

MapFileReader 的 JSON 解析功能需要 nlohmann/json 库。以下是几种安装方法：

## 方法 1: 使用 vcpkg (推荐 - Windows)

### 1.1 安装 vcpkg
如果还没有安装 vcpkg：

```powershell
# 克隆 vcpkg 仓库
cd C:\
git clone https://github.com/Microsoft/vcpkg.git
cd vcpkg

# 运行 bootstrap 脚本
.\bootstrap-vcpkg.bat

# 将 vcpkg 集成到系统
.\vcpkg integrate install
```

### 1.2 安装 nlohmann-json
```powershell
.\vcpkg install nlohmann-json:x64-windows
```

### 1.3 编译项目时添加参数
```powershell
# 使用 CMake
cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build

# 使用 g++
g++ -DUSE_JSON -std=c++17 example_json_reader.cpp src/*.cpp -I. -IC:/vcpkg/installed/x64-windows/include -o json_reader
```

## 方法 2: 手动下载头文件 (最简单)

### 2.1 下载单个头文件
访问：https://github.com/nlohmann/json/releases

下载最新版本的 `json.hpp` 文件

### 2.2 放置文件
创建目录并放置文件：
```
MetroMap/
  include/
    nlohmann/
      json.hpp    <-- 放在这里
```

或者直接放在 include 目录：
```cpp
// 然后在 MapFileReader.cpp 中修改 include 为：
#include "json.hpp"
```

### 2.3 编译
```powershell
# 使用 g++
g++ -DUSE_JSON -std=c++17 example_json_reader.cpp src/*.cpp -I. -o json_reader

# 使用 cl (MSVC)
cl /DUSE_JSON /EHsc /std:c++17 /I. example_json_reader.cpp src\*.cpp
```

## 方法 3: 使用 Conan

### 3.1 创建 conanfile.txt
```ini
[requires]
nlohmann_json/3.11.3

[generators]
cmake
```

### 3.2 安装依赖
```bash
conan install . --output-folder=build --build=missing
```

### 3.3 使用 CMake 编译
```bash
cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=build/conan_toolchain.cmake
cmake --build build
```

## 方法 4: Git Submodule

### 4.1 添加为子模块
```bash
cd MetroMap
git submodule add https://github.com/nlohmann/json.git external/json
```

### 4.2 在 CMakeLists.txt 中添加
```cmake
add_subdirectory(external/json)
target_link_libraries(your_target PRIVATE nlohmann_json::nlohmann_json)
```

## 验证安装

创建一个测试文件 `test_json.cpp`：

```cpp
#include <iostream>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

int main() {
    json j;
    j["test"] = "success";
    std::cout << j.dump() << std::endl;
    return 0;
}
```

编译并运行：
```powershell
g++ -std=c++17 test_json.cpp -I. -o test_json
./test_json
```

如果输出 `{"test":"success"}`，说明安装成功！

## CMake 配置示例

如果使用 CMake，创建或修改 `CMakeLists.txt`：

```cmake
cmake_minimum_required(VERSION 3.15)
project(MetroMap)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 查找 nlohmann/json
find_package(nlohmann_json REQUIRED)

# 添加可执行文件
add_executable(json_reader 
    example_json_reader.cpp
    src/MapFileReader.cpp
    src/BaseVertexProperty.cpp
    src/BaseEdgeProperty.cpp
    src/BaseUGraphProperty.cpp
    src/BaseGraphProperty.cpp
    src/BaseLineProperty.cpp
    src/BaseSectionProperty.cpp
    src/Coord2.cpp
    src/Commons.cpp
)

# 包含目录
target_include_directories(json_reader PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# 链接库
target_link_libraries(json_reader PRIVATE nlohmann_json::nlohmann_json)

# 启用 JSON 支持
target_compile_definitions(json_reader PRIVATE USE_JSON)

# 查找 Boost (如果需要)
find_package(Boost REQUIRED)
target_link_libraries(json_reader PRIVATE Boost::boost)
```

## 编译命令总结

### 使用 g++ (安装了 nlohmann/json 后)
```powershell
g++ -DUSE_JSON -std=c++17 ^
    example_json_reader.cpp ^
    src/MapFileReader.cpp ^
    src/BaseVertexProperty.cpp ^
    src/BaseEdgeProperty.cpp ^
    src/BaseUGraphProperty.cpp ^
    src/BaseGraphProperty.cpp ^
    src/BaseLineProperty.cpp ^
    src/BaseSectionProperty.cpp ^
    src/Coord2.cpp ^
    src/Commons.cpp ^
    src/VisualizeSVG.cpp ^
    -I. ^
    -o json_reader
```

### 使用 MSVC (Visual Studio)
```powershell
cl /DUSE_JSON /EHsc /std:c++17 /I. ^
   example_json_reader.cpp ^
   src\*.cpp ^
   /Fe:json_reader.exe
```

## 遇到问题？

### 错误：找不到 nlohmann/json.hpp
- 确保已正确安装库
- 检查 include 路径是否正确
- 尝试使用绝对路径

### 错误：未定义 USE_JSON
- 在编译时添加 `-DUSE_JSON` 或 `/DUSE_JSON`

### 运行时错误：找不到 JSON 文件
- 确保 `input/bvg.input.json` 文件存在
- 使用正确的相对路径或绝对路径

## 支持

如果安装过程中遇到问题，可以查看：
- [nlohmann/json 官方文档](https://json.nlohmann.me/)
- [vcpkg 文档](https://vcpkg.io/)
- [CMake 文档](https://cmake.org/documentation/)
