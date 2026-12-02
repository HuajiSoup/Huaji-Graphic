> 本文记录上一阶段的立方体实现。当前代码已拆分为场景层和渲染库，并使用轨迹摄像机；请参阅 [当前结构](scene-and-renderer.md)。

# 从彩色三角形到三维立方体

这份文档对应 `my-learn` 当前的代码。建议先运行程序，看到旋转的彩色立方体，再按下面的顺序阅读。无需先掌握全部 Vulkan 创建结构体。

## 1. 这次做成了什么

原来的程序显示一个固定的二维三角形，现在显示一个持续旋转的三维立方体：

- 立方体由 8 个角点、12 个三角形构成。
- 顶点位置和颜色存放在 C++ 创建的顶点缓冲中。
- 通过索引缓冲复用顶点。
- 相机位于世界坐标 `(0, 0, 3)`，朝 `-Z` 方向观察原点。
- 使用 45 度垂直视野角的透视投影，近裁剪面为 0.1，远裁剪面为 100。
- 深度测试保证近处表面遮挡远处表面。
- 调整窗口大小时重新创建深度图，并使用新的宽高比计算投影。

颜色仍来自顶点插值，没有灯光、法线、纹理或材质。看到渐变不等于已经实现光照。

原有可执行文件名 `vulkan_triangle`、着色器名 `triangle.vert/frag` 和 VS Code 任务名继续保留，以便既有运行和调试配置继续使用；窗口标题改为 `Vulkan 3D cube`。文件名不限制程序能画什么。

## 2. 怎么运行和调试

在 `graphic-learn` 根目录运行：

```bash
cmake -S my-learn -B my-learn/build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build my-learn/build --parallel
./my-learn/build/vulkan_triangle
```

按 Esc 或关闭窗口退出。程序按时间自动旋转，没有实现鼠标或键盘相机控制。

VS Code 中仍可按 **Ctrl+Shift+B** 编译并运行。需要断点调试时，安装在 WSL 侧的 Microsoft C/C++ 扩展和 GDB，选择现有 `my-learn: 调试 Vulkan 三角形` 配置后按 **F5**。配置名称是沿用的标签，实际启动的是立方体程序。

短时运行及数学检查：

```bash
./my-learn/build/vulkan_triangle --frames 120
ctest --test-dir my-learn/build --output-on-failure
```

`--frames` 按成功绘制的帧数退出，不固定动画角度。测试检查矩阵的近远深度、透视缩小、Y 翻转和乘法顺序，不代替画面验收。

## 3. 修改地图

| 文件或函数 | 原来 | 现在 |
| --- | --- | --- |
| `src/main.cpp` 中的应用类 | `TriangleApp` | `CubeApp` |
| `createGeometry`（新增） | 顶点写在 GLSL 中 | 创建顶点、索引缓冲并上传数据 |
| `memoryType` / `uploadBuffer`（新增） | 没有模型缓冲内存 | 选择内存、分配、绑定、映射并复制数据 |
| `src/math.hpp`（新增） | 无矩阵 | 矩阵乘法、平移、旋转、Vulkan 透视投影 |
| `shaders/triangle.vert` | 通过内置索引读取固定数组 | 读取顶点属性，用 MVP 转换位置 |
| `shaders/triangle.frag` | 输出插值颜色 | 无需修改 |
| `createPipeline` | 无顶点输入和深度状态 | 声明顶点布局、push constants、深度测试 |
| `createDepthResources`（新增） | 无深度图 | 创建与窗口大小一致的深度图和视图 |
| `createRenderPass` | 一个颜色附件 | 颜色和深度两个附件，并配置同步依赖 |
| `createSwapchainResources` | 每个 framebuffer 关联颜色视图 | 额外关联深度视图 |
| `recordCommands` | 清背景并 `vkCmdDraw` | 清颜色和深度、传矩阵、绑定缓冲、索引绘制 |
| 资源销毁函数 | 清理交换链等资源 | 额外清理深度图、模型缓冲及对应内存 |
| `CMakeLists.txt` | 应用与 shader 构建 | 另加一个可由 CTest 运行的矩阵测试 |
| `examples/triangle/`（新增） | 无对照副本 | 保存迁移前两个 shader，包括你调整的 0.8 红绿颜色 |

`examples/triangle` 仅为原始着色器对照，不是独立可运行目标。当前顶点输入布局已经改变，不能只把旧 shader 复制回来就完整恢复旧程序。

## 4. 为什么增加 Z 还不够

旧代码直接输出：

```glsl
gl_Position = vec4(positions[gl_VertexIndex], 0.0, 1.0);
```

这里输出的已经是**裁剪空间坐标**，并不是任意的世界坐标。其 `w` 固定为 1，因此没有产生随距离变化的透视缩小。

三维物体首先需要在自己的坐标系中描述形状，然后根据物体摆放、相机位置和镜头参数，计算出裁剪空间坐标：

```text
模型坐标 → Model → 世界坐标 → View → 观察坐标
         → Projection → 裁剪坐标 → 裁剪和透视除法
         → 标准化设备坐标 → 视口变换 → 窗口位置
```

流水线最后仍然把三角形光栅化为二维图像。三维渲染的关键是投影之前的空间关系，以及深度带来的遮挡。

## 5. 从三个点变成一个模型

C++ 中定义了：

```cpp
struct Vertex {
    float position[3];
    float color[3];
};
```

一个顶点包含 `(x,y,z)` 和 `(r,g,b)`，总共 6 个 float，当前布局占 24 字节。立方体角点的每个坐标分量取 `-0.5` 或 `0.5`，因此模型以原点为中心、边长为 1。

一个正方形面由两个三角形构成。例如 `+Z` 面的索引是：

```text
4, 5, 6
4, 6, 7
```

这两组三元组分别引用顶点数组中的角点。六个面共 `6 × 2 × 3 = 36` 个索引，索引类型为 `uint16_t`。位置和颜色数据只保存 8 份。

共享角点也意味着共享颜色。以后如果每个面需要不同法线或独立纹理坐标，常会拆成 24 个顶点：几何位置相同的角点也可以有不同的顶点属性。

`uploadBuffer` 的步骤是：创建 `VkBuffer` → 查询内存要求 → 分配内存 → 绑定内存 → 映射 → `memcpy` → 取消映射。

这里使用 `HOST_VISIBLE | HOST_COHERENT` 内存，方便 CPU 直接上传这个很小的模型；不需要额外执行 flush。这是教学实现。更大的静态模型通常通过 staging buffer 复制到适合设备访问的内存，这次没有引入该流程。

## 6. Vulkan 怎么理解这些字节

缓冲区本身只是字节，Vulkan 不知道 C++ 的 `Vertex` 类型。需要在 `createPipeline` 明确声明：

| 概念 | 本例配置 | 含义 |
| --- | --- | --- |
| binding | 0 | 顶点缓冲输入槽 |
| stride | `sizeof(Vertex)` | 相邻顶点的字节间隔 |
| input rate | `VERTEX` | 每个顶点读取一组数据 |
| location 0 | 三个 float，偏移 `offsetof(Vertex, position)` | 位置 |
| location 1 | 三个 float，偏移 `offsetof(Vertex, color)` | 颜色 |

GLSL 与之对应：

```glsl
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inColor;
```

注意 binding 和 location 不是一回事：一个 binding 提供的同一个缓冲可以包含多个属性 location。

绘制前使用 `vkCmdBindVertexBuffers` 绑定缓冲，用 `vkCmdBindIndexBuffer` 指定索引缓冲和索引类型，最后调用：

```cpp
vkCmdDrawIndexed(command, indexCount, 1, 0, 0, 0);
```

它表示使用 36 个索引绘制一个实例，按三角形列表组装出 12 个三角形。索引绘制可以复用顶点处理结果，不应简单认为每个索引必定导致一次独立的顶点着色器执行。

## 7. Model、View、Projection 分别做什么

### Model：让物体在世界里旋转

```cpp
const float angle = static_cast<float>(glfwGetTime() * 0.65);
const auto model = math::rotationY(angle) * math::rotationX(0.45f);
```

这里用弧度。先绕 X 轴倾斜 0.45 弧度，再绕 Y 轴持续旋转。模型原点在立方体中心，所以它绕自身中心旋转。

本例采用列向量，矩阵从右向左作用；交换乘法顺序通常会改变结果。使用实际时间而不是“每帧加固定角度”，让转速不直接随帧率变化。

### View：把世界改写成相机的坐标

```cpp
const auto view = math::translation(0.0f, 0.0f, -3.0f);
```

相机在 `(0,0,3)`，没有旋转，朝 `-Z` 方向看。观察矩阵使用相机变换的逆，因此把世界整体向 `-Z` 平移 3，而不是向 `+Z` 平移。

这是一个固定相机的简化实现，没有实现通用 `lookAt`。原点转换到观察空间后位于 `(0,0,-3)`，即相机前方 3 个单位。

### Projection：决定透视和可见范围

```cpp
const auto projection = math::perspective(
    0.785398163f, // 45 度，转换成弧度
    static_cast<float>(extent.width) / extent.height,
    0.1f,
    100.0f);
```

宽高比来自实际 framebuffer extent。它可以避免宽窗口将立方体横向拉伸。近远平面是沿观察方向定义的裁剪边界，不是物体到相机的球面距离。

本例的投影矩阵使 `w_clip = -z_view`。例如，同样的横坐标在观察深度 -4 时，透视除法后的横向偏移是深度 -2 时的一半，于是产生近大远小。

注意两项 Vulkan 约定：

1. 标准配置下，透视除法后的深度范围为 `[0,1]`。`math.hpp` 将近裁剪面映射到 0，远裁剪面映射到 1。
2. 继续使用正高度 viewport，但在投影矩阵中翻转 Y，让世界空间的 `+Y` 仍显示在画面上方。不要再叠加一次相同的 Y 翻转。

相机前方在观察空间是负 Z，但可见点最终的 NDC 深度是非负的。这两个 Z 属于不同坐标空间，并不矛盾。

### 合成与存储

```cpp
const auto mvp = projection * view * model;
```

GLSL 中：

```glsl
gl_Position = transform.mvp * vec4(inPosition, 1.0);
```

`vec4(...,1)` 将三维位置写成齐次坐标。顶点着色器输出的是裁剪坐标，不要在这里手动除以 w；裁剪、透视除法及后续处理由流水线完成。

`math::Mat4` 以列主序保存 16 个 float，占 64 字节，和当前 GLSL `mat4` 的布局一致。`at(row,column)` 内部访问 `data[column*4+row]`。存储顺序和矩阵作用顺序是两个概念，需要分别保持一致。

## 8. 矩阵怎么从 C++ 传入 shader

shader 中新增：

```glsl
layout(push_constant) uniform Transform {
    mat4 mvp;
} transform;
```

创建 pipeline layout 时声明对应范围：顶点阶段、偏移 0、长度 64 字节。录制每帧命令时调用：

```cpp
vkCmdPushConstants(command, pipelineLayout,
    VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(mvp), &mvp);
```

Push constants 适合少量经常更新的参数。本例只传一个 64 字节矩阵，在 Vulkan 保证的最小容量以内，因此不需要先引入 descriptor set 和 uniform buffer。

这个调用将参数值记录到命令缓冲中，并不是让 GPU 之后去读取 C++ 局部变量的地址。因此 `mvp` 离开作用域不会导致悬空读取。

以后为多个物体、灯光、材质传大量数据时，再引入 uniform/storage buffers 和 descriptor。当前 CPU 先合成 MVP，所以 shader 没有单独拿到世界坐标；实现光照或雾时可能需要分别传递矩阵及世界位置等数据。

## 9. 深度缓冲为什么不可缺少

如果只有颜色缓冲，后绘制的远处三角形也可能覆盖近处表面。绘制顺序不是空间远近关系。

深度缓冲为采样位置保存当前已写入的深度。本例每帧清为 1，并启用：

```cpp
depth.depthTestEnable = VK_TRUE;
depth.depthWriteEnable = VK_TRUE;
depth.depthCompareOp = VK_COMPARE_OP_LESS;
```

新片段深度更小时，才通过深度测试并更新颜色和深度。颜色写入还受其他流水线状态影响；本例没有透明混合等额外逻辑。

完整接入涉及四个地方：

1. `createDepthResources` 查询格式支持，优先使用 `D32_SFLOAT`，否则尝试 `D16_UNORM`；创建图像、设备内存和 depth image view。
2. Render pass 增加深度附件，subpass 引用它，并声明覆盖早期/晚期深度测试的同步依赖。布局转换由 render pass 管理。
3. 每个 framebuffer 包含交换链颜色视图和深度视图；清屏时同时提交颜色值和深度值。
4. Pipeline 启用深度测试及写入；重建和退出时正确释放资源。

本例关闭背面剔除，仍然能正确遮挡，因为背面剔除与深度测试是不同机制。前者按三角形朝向排除面，后者按深度决定遮挡。

深度是投影后的数值，通常不与真实距离线性对应。今后在云雾 shader 中用场景深度推导距离，需要考虑深度重建，不能直接把深度值当米数。

## 10. 为什么深度图要跟随窗口重建

深度图和颜色目标使用同样的宽高。窗口尺寸改变后，旧深度图不能继续承担新尺寸 framebuffer 的附件。

现在重建过程是：等待设备空闲 → 销毁 framebuffer、深度图等旧资源 → 按新尺寸重新创建。投影矩阵在每帧根据当前 extent 计算，因此宽高比也随之更新。

当前只允许一个在途帧：CPU 等待上一帧 fence 后才提交下一帧。配合 render pass 的深度访问依赖，所有 framebuffer 可以共享同一张深度图。如果未来改成多个并行在途帧，需要重新设计深度资源分配和同步，不能直接沿用共享方案。

顶点和索引缓冲与窗口尺寸无关，因此只在初始化时创建一次，退出时销毁。销毁图像/缓冲后再释放绑定的内存；不能在 GPU 仍使用资源时提前释放。

## 11. 一帧完整发生了什么

```text
CPU 等待上一帧完成
  → 获取交换链图像
  → 计算当前旋转角度和 MVP
  → 录制清颜色、清深度、绑定管线、传矩阵、绑定模型、索引绘制
  → 提交队列
      → 读取顶点属性
      → 顶点着色器将模型位置转换为裁剪坐标
      → 图元组装、裁剪、透视除法、视口变换
      → 光栅化和颜色插值
      → 片段着色器、深度测试及颜色写入
  → 等待绘制完成信号量后提交呈现
```

深度测试在实现允许时可提前执行；上图是便于理解的数据关系，不保证硬件内部每一步都严格按图中顺序执行。

片段着色器保持原样：它只把插值颜色加上 alpha=1 输出。三维投影由顶点处理和后续固定功能完成，因此不需要为“变成三维”重写片段着色器。

## 12. 建议自己动手做的实验

每次只改一项，保存后重新编译并启动：

1. 把 `angle` 暂时改成 `0.0f`，观察固定倾斜姿态。
2. 把 view 的 Z 平移从 -3 改成 -5，观察物体变小。这里是在把相机向后移。
3. 把视野角从约 0.785 改成约 1.047（60 度），观察相同距离下物体变小。
4. 暂时关闭深度测试，观察某些角度下后绘制表面错误覆盖前表面，然后恢复。
5. 改变窗口宽高，检查立方体比例是否保持正常。
6. 修改 `createGeometry` 中的颜色，再让片段着色器输出固定红色，比较顶点颜色和最终输出之间的关系。

先用这些实验理解空间和数据流。之后可以依次加入自由相机、法线与简单光照、模型加载，再学习场景深度采样和云雾的光线步进。

## 13. 验证范围与参考资料

本次在 WSL2 的 llvmpipe 软件 Vulkan 上完成 Debug 构建并绘制 120 帧，程序正常退出；除了已有的 ICD 3 加载失败并跳过的 loader 警告，未报告新的校验层警告或错误。矩阵数值检查通过。此结果不代表独立显卡或移动端性能，也不等于自动验收了窗口调整、最小化恢复等交互。

- [Khronos：Push constants](https://docs.vulkan.org/guide/latest/push_constants.html)：少量参数的传递和 pipeline layout 范围。
- [Khronos Vulkan 教程](https://docs.vulkan.org/tutorial/latest/)：顶点缓冲、坐标变换和深度缓冲的完整学习路径。官方教程代码的封装方式可能与本例的 C API 不同。
