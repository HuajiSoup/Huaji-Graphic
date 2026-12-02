# 滑稽水怪正在试图学习图形学！

滑稽水怪正在试图制作下一个原神。。

**阶段总记录：[图形学学习与项目适配进度](docs/learning-progress.md)**，涵盖图形学实践、AI 辅助实现说明、前辈项目适配及后续方向。

## 当前实验：轨迹摄像机、云雾与阴影

独立的 **C++17 + Vulkan 1.0 + GLFW** 示例。地面、三个方块和四根立柱组成简单场景，
摄像机每 24 秒环绕一周并始终看向场景中心，加入程序化体积云雾、方向光阴影和漫反射光照。
无需新装依赖，也不需要尚未拿到的 alib5 配套源码。

**阅读说明：[场景、摄像机与 Vulkan 封装](docs/scene-and-renderer.md)。**
前一阶段的学习记录：[从彩色三角形到三维立方体](docs/2d-to-3d.md)。
支持窗口缩放、最小化/恢复；按 **F** 切换云雾、**H** 切换阴影，按 Esc 退出。

**算法说明：[简单云雾与阴影](docs/fog-and-shadows.md)。**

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
CMake 配置 → Ninja 编译 C++ 和着色器 → 启动场景窗口
```

任何一步失败都会阻止后续步骤，错误在终端中显示。按 Esc 关闭场景窗口后可以再次运行。
这组任务不需要 CMake Tools 或 Code Runner 扩展，也不依赖当前打开的是 `.cpp` 还是 shader。
仅编译时，通过“终端 → 运行任务”选择 `my-learn: 编译`。
两个目录也提供了 `launch.json`；安装 WSL 侧的 Microsoft C/C++ 扩展与 GDB 后，
选择已有调试配置并按 F5，可先编译再启动调试。任务和程序名称仍沿用 triangle。

CMake 负责描述源文件、依赖库和编译规则；Ninja 根据这些规则调用 g++ 和
glslangValidator；VS Code 任务将命令串起来。修改后会增量编译，未变化的文件不会重复编译。
配置任务也会生成 `build/compile_commands.json`，供代码补全工具读取真实编译参数。

### 文件与代码阅读顺序

| 文件 | 职责 |
| --- | --- |
| `src/main.cpp` | 创建场景和 Renderer，启动主循环 |
| `src/scene.hpp` / `src/scene.cpp` | 网格、物体变换、场景摆放和摄像机轨迹，不含 Vulkan API |
| `src/math.hpp` | 矩阵、lookAt 与 Vulkan 投影 |
| `src/render/renderer.hpp` | 对场景层公开的渲染接口 |
| `src/render/renderer.cpp` | 设备、交换链、深度缓冲、管线、逐帧录制、同步和释放 |
| `src/render/buffer.hpp` | 顶点/索引/每帧 uniform 缓冲上传与更新及自动释放 |
| `src/render/shadow_map.hpp` | 1024×1024 可采样深度图、光源 render pass 与同步依赖 |
| `third_party/ave/` | 从 AVE 复用的交换链策略及精简适配的管线绑定，含来源许可证 |
| `shaders/triangle.vert` | 顶点变换和世界空间法线 |
| `shaders/triangle.frag` | 漫反射、表面阴影与到表面的雾积分 |
| `shaders/atmosphere.glsl` | 共享 uniform、三维噪声、云雾密度、透射与散射、阴影采样 |
| `shaders/shadow.vert` | 从光源视角生成深度 |
| `shaders/sky.vert` / `sky.frag` | 全屏天空及天空方向的云雾积分 |

这是 AVE 部分功能的精简移植与学习项目后端重构，**没有移入完整 AVE 引擎**。
原版仍依赖 alib5、C++26 反射等；具体来源和差异见上述阅读说明。
程序名及 shader 文件名沿用 triangle，因此原有 VS Code 任务仍可使用。

每个物体通过 push constants 传入两个矩阵，共 128 字节。一个在途帧确保共享深度图安全，
呈现信号量按交换链图像分配。网格初始化时上传，摄像机运动只更新矩阵。
每帧另通过 176 字节 UBO 提供光源矩阵、相机和雾参数；描述符还绑定阴影深度纹理。
当前使用同一个队列族进行图形绘制和呈现，未实现表面贴图、透明物体或硬件光线追踪。
云雾默认沿视线采样 24 步，是入门实现，尚未采用低分辨率积分、时间重投影等优化。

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

当前已在 llvmpipe 软件 Vulkan 上完成 Debug 编译、数学/场景/交换链测试，以及云雾和阴影开关、窗口缩放的运行与截图检查。
已有的 ICD 3 加载失败警告仍存在，但未报告新的 Vulkan 校验层警告或错误。
这不代表移动 GPU 性能或所有交互已验收；详细验证范围见迁移文档。

参考：[Khronos Vulkan 教程](https://docs.vulkan.org/tutorial/latest/)、
[交换链信号量复用](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html)、
[Microsoft WSL GUI 应用说明](https://learn.microsoft.com/en-us/windows/wsl/tutorials/gui-apps)。
