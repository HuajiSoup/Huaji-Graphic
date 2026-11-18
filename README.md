# 滑稽水怪正在试图学习图形学！

滑稽水怪正在试图制作下一个原神。。

## 第一个实验：Vulkan 彩色三角形

独立的 **C++17 + Vulkan 1.0 + GLFW** 示例，不依赖 UnlimitedLife、AVE 或 alib5。
使用传统 Render Pass，显示一个深色背景上的 RGB 插值三角形。
支持调整窗口大小、最小化/恢复；按 Esc 或关闭窗口退出。

### 构建运行（Ubuntu / WSL2 Ubuntu）

在自己的 WSL Ubuntu 终端安装依赖：

```bash
sudo apt-get update
sudo apt-get install build-essential cmake ninja-build libvulkan-dev \
    libglfw3-dev glslang-tools vulkan-tools vulkan-validationlayers mesa-vulkan-drivers
```

在本目录执行：

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
./build/vulkan_triangle
```

构建时自动将 GLSL 编译成 `build/shaders/*.spv`。程序使用构建目录的绝对路径读取
着色器，因此不要求从特定工作目录启动；移动构建目录后应重新配置构建。
Debug 构建会在可用时启用 `VK_LAYER_KHRONOS_validation`，警告和错误输出到终端。
Release 构建默认不启用校验层。

短时运行检查（实际绘制 120 帧后退出）：

```bash
./build/vulkan_triangle --frames 120
```

### VS Code 一键编译并运行

使用 VS Code 的 WSL 扩展，在 WSL 中打开 `graphic-learn` 或单独打开 `my-learn`，
确认左下角显示 WSL 连接。两个目录均已提供 `.vscode/tasks.json`。

保存修改后按 **Ctrl+Shift+B**，自动按顺序执行：

```text
CMake 配置 → Ninja 编译 C++ 和着色器 → 启动三角形窗口
```

任何一步失败都会阻止后续步骤，错误在终端中显示。按 Esc 关闭三角形窗口后可以再次运行。
这组任务不需要 CMake Tools 或 Code Runner 扩展，也不依赖当前打开的是 `.cpp` 还是 shader。
仅编译时，通过“终端 → 运行任务”选择 `my-learn: 编译`。
这些是构建任务，快捷键不是 F5；F5 调试还需要单独配置调试器。

CMake 负责描述源文件、依赖库和编译规则；Ninja 根据这些规则调用 g++ 和
glslangValidator；VS Code 任务将命令串起来。修改后会增量编译，未变化的文件不会重复编译。
配置任务也会生成 `build/compile_commands.json`，供代码补全工具读取真实编译参数。

### 文件与代码阅读顺序

| 文件/函数 | 职责 |
| --- | --- |
| `CMakeLists.txt` | 查找 Vulkan/GLFW，编译 C++，调用 glslangValidator 编译着色器 |
| `shaders/triangle.vert` | 按 `gl_VertexIndex` 输出三个顶点的裁剪空间位置和 RGB 颜色 |
| `shaders/triangle.frag` | 接收光栅化阶段插值后的颜色，输出片元 RGBA |
| `src/main.cpp`：`run` | 按顺序初始化，处理事件，循环绘制 |
| `initWindow` | 用 GLFW 创建窗口；不创建 OpenGL 上下文 |
| `createInstance` | 创建 Vulkan 实例，接入窗口系统扩展和调试消息 |
| `pickPhysicalDevice` / `createDevice` | 选择支持图形和呈现的设备，创建逻辑设备及队列 |
| `createSwapchainResources` | 创建交换链、图像视图和帧缓冲，确定实际绘制尺寸 |
| `createRenderPass` | 声明颜色附件、清屏/保存操作和图像布局转换 |
| `createPipeline` | 组合着色器、三角形拓扑、光栅化和颜色输出等状态 |
| `createCommandsAndSync` | 创建命令池、命令缓冲，以及同步用的信号量和 fence |
| `recordCommands` | 录制清屏、绑定管线、设置视口、绘制三个顶点 |
| `drawFrame` | 等待上一帧 → 获取图像 → 录制 → 提交 → 呈现 |
| `recreateSwapchain` / `cleanup` | 处理窗口尺寸变化，并释放资源；初始化异常时也会清理 |

这里的 **fence 供 CPU 等待 GPU 提交完成**，**semaphore 用于获取图像、绘制和呈现之间的同步**。
为方便学习，只保留一个在途帧；用于呈现的 `renderFinished` 信号量按交换链图像分配，
避免将“绘制完成”和“呈现已用完信号量”混为一谈。

第一个实验没有顶点缓冲、描述符、纹理、深度缓冲或相机。顶点直接写在顶点着色器中，
`vkCmdDraw(command, 3, 1, 0, 0)` 让 GPU 调用三次顶点着色器，形成一个三角形。
接下来可以把顶点移到顶点缓冲，再加入变换矩阵和深度缓冲，扩展成三维立方体。
本例要求同一个队列族支持图形与呈现，暂未实现独立呈现队列。

### WSL2 能运行吗？

**可以，但需要同时具备窗口显示通道和可用的 Vulkan 实现。WSLg 能显示窗口，并不代表
Vulkan 已经具备 GPU 加速。**

先在 WSL 终端检查：

```bash
echo "$DISPLAY"
vulkaninfo --summary
```

- 有 WSLg 且 Vulkan 设备支持窗口呈现时，可以运行本例。
- `vulkaninfo` 中设备类型是 `CPU`（名称可能包含 llvmpipe/lavapipe），表示使用 CPU 软件
  Vulkan。可以用来学习三角形和调试，不能用它衡量移动 GPU 的渲染性能。
- 真正的 GPU Vulkan 路径取决于 Windows 驱动、WSL GPU 通道和发行版内的 Vulkan ICD；
  部分环境使用 Mesa Dozen (`dzn`) 转译到 D3D12。安装上述软件包不保证自动获得此路径。
- `vulkaninfo` 报无法创建实例/找不到设备：先排查 Vulkan loader/ICD；GLFW 报无法连接
  display：先排查 WSLg。不要通过修改三角形着色器解决驱动或显示环境问题。

需要更新 WSL 时，在 Windows PowerShell 执行 `wsl --update`，随后 `wsl --shutdown` 并
重新进入发行版；Windows 显卡驱动也应支持 WSL。不要在 WSL 内直接照搬原生 Linux
内核显卡驱动安装步骤。

本次实现环境检测到 WSL2 内核、`DISPLAY=:0`、`WAYLAND_DISPLAY=wayland-0` 和 `/mnt/wslg`；
但当前执行环境缺少 CMake、g++、GLFW/Vulkan 开发文件及 Vulkan loader，也未看到
`/dev/dxg`。因此**本次未完成编译或窗口画面验收**；这些结果只描述当前执行环境，
最终请以上述命令在你自己的 WSL 终端中的结果为准。

参考：[Khronos Vulkan 教程](https://docs.vulkan.org/tutorial/latest/)、
[交换链信号量复用](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html)、
[Microsoft WSL GUI 应用说明](https://learn.microsoft.com/en-us/windows/wsl/tutorials/gui-apps)。
