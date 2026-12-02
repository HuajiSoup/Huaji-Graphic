# 场景、摄像机与 Vulkan 封装

现在运行程序，会看到一块地面、三个彩色方块和四根灰色立柱。物体静止，摄像机沿固定轨迹环绕。光源方向固定，物体各面的明暗帮助你判断空间朝向。后续已加入云雾与阴影，具体见 [算法说明](fog-and-shadows.md)。

## 1. 这次移植了什么

完整 AVE 的实例、设备、缓冲和反射系统通过公共头文件依赖 alib5，不能只复制几个类就脱离依赖运行。因此当前实现是**独立的精简移植与后端重构**，不提供原版 AVE 的 API 或 ABI 兼容性，也没有把完整引擎复制进来。

| 当前文件 | 来源与处理 |
| --- | --- |
| `third_party/ave/swapchain_policy.inl` | 原样复制自 `UnlimitedLife-Linux/src/AVE/render/swapchain_policy.inl`，实际用于交换链尺寸和变换选择 |
| `third_party/ave/pipeline_binding.hpp` | 从 `include/AVE/render/pipeline.h` 中管线绑定、push constant 的写法精简适配；去掉 alib5 类型、共享所有权和描述符功能 |
| `tests/swapchain_policy_test.cpp` | 原项目的策略测试，仅修改 include 路径 |
| `src/render/renderer.cpp` | 重构自本学习项目原来的 Vulkan 后端，采用场景与底层分离的接口；不是从 AVE 整体复制 |
| `src/render/buffer.hpp` | 学习版 RAII 缓冲封装，负责上传和释放，不是原版 AVE Buffer |

AVE 来源文件的 MIT 许可证保存在 `third_party/ave/LICENSE`。构建时不读取相邻 UnlimitedLife-Linux 目录，之后移动学习项目也能独立编译。代码保持 C++17 和 Vulkan 1.0，不需要新装依赖。

## 2. 从哪里开始读

```text
main.cpp
  ├─ makeDemoScene()      ← scene.cpp：生成网格，摆放物体
  └─ Renderer::run()
       ├─ 初始化窗口、Vulkan、缓冲与管线
       └─ 每帧
            ├─ cameraAt(时间) → 摄像机位置与目标
            ├─ Camera::viewProjection(宽高比)
            ├─ 每个物体：传矩阵，绘制对应网格
            └─ 提交并呈现
```

`main.cpp` 和 `scene.cpp` 不使用 `VkDevice`、`VkBuffer` 等 Vulkan 类型。`Renderer` 的公开头文件也不暴露 Vulkan 句柄。`Impl` 是隐藏实现：真实设备、窗口、交换链和同步对象都放在 `.cpp` 内，析构时等待绘制结束并按顺序释放。

`Buffer` 禁止复制，避免同一资源被释放两次。初始化中途失败也会释放已经创建的缓冲或内存。当前使用 CPU 可见且一致的内存直接上传，适合小场景；大场景可在这一层增加 staging 上传，而场景代码无需跟着改变。

这是一个小型前向光栅化渲染器。它已经封装了运行当前场景需要的底层流程，但还不是完整的材质系统、资源管理系统或通用计算框架。

## 3. 网格与物体是两回事

`Mesh` 保存顶点和索引，描述物体长什么样；`Object` 保存网格编号和 model 矩阵，描述这个网格放在哪里。

盒子的局部坐标范围为 `[-0.5, 0.5]`。变换按下面的顺序组合：

```cpp
model = translation(x,y,z) * rotationY(yaw) * scale(sx,sy,sz);
```

使用列向量，所以最右边的缩放最先发生，然后旋转，最后平移。地面也是一个很扁的盒子，它的顶面在 `y=0`。模型不需要为每个摆放位置复制一份顶点。

每个盒子有 24 个顶点、36 个索引。每个面使用独立的四个顶点，使棱边两侧可以拥有不同法线。即使两个顶点位置相同，只要法线不同，就不能合并成同一个完整顶点属性。

后端将网格合并上传到顶点和索引缓冲，记录每个网格的索引起点、索引数量、顶点偏移。绘制物体时选取相应范围即可。当前几何体使用 32 位索引。

## 4. 相机沿什么轨迹运动

`cameraAt(seconds)` 每 24 秒完成一周：

```text
angle = 2π × (seconds mod 24) / 24
eye   = (8.5 sin(angle), 4 + 0.6 sin(2 angle), 8.5 cos(angle))
target = (0, 0.7, 0)
```

相机在 XZ 平面绕圈，高度轻微上下变化，始终看向同一个目标。`lookAt(eye, target)` 计算 view 矩阵，把世界空间变换到相机空间。相机位置本身不是 view 矩阵：view 包含观察方向和相机变换的逆。

每帧计算：

```cpp
vp  = projection * view;
mvp = vp * object.model;
```

投影使用 50 度垂直视场角、0.1 到 80 的裁剪距离，深度范围符合 Vulkan 的 `[0,1]`。窗口缩放后使用新的宽高比。轨迹使用运行经过的时间，不按帧数推进，因此改变帧率不会改变轨迹周期。

想固定相机，只需在 `main.cpp` 替换回调：

```cpp
renderer.run(scene, [](double) {
    return Camera{{7, 4, 7}, {0, 0.7f, 0}};
}, frameLimit);
```

相机位置不能与目标重合，默认向上方向 `(0,1,0)` 不能与观察方向平行。

## 5. shader 接收到什么

顶点有三个输入属性：位置 `location=0`、颜色 `location=1`、法线 `location=2`。后端创建管线时明确指定每项的偏移和顶点步长。

每次画一个物体，通过 push constants 传入两个列主序矩阵：`mvp` 和 `model`，共 128 字节，符合 Vulkan 保证的最小 push constant 容量。顶点 shader 使用：

```glsl
gl_Position = transform.mvp * vec4(inPosition, 1.0);
worldNormal = transpose(inverse(mat3(transform.model))) * inNormal;
```

位置的齐次分量使用 `1.0`，使平移按正常的点坐标参与计算。之前你改为 `2.0` 的写法在这里恢复为 `1.0`，这样场景尺寸和物体位置与 C++ 的数值一致。

地面、立柱等存在非均匀缩放，因此法线采用 model 的逆转置矩阵变换；不能直接对法线应用位置的 MVP。不要将物体某个缩放轴设为零，否则矩阵不可逆。

片元 shader 将插值后的法线归一化，再计算 Lambert 漫反射：

```glsl
diffuse = max(dot(normalize(worldNormal), toLight), 0.0);
color = baseColor * (0.22 + 0.78 * diffuse);
```

上面是最初版本的光照公式。当前在 diffuse 项中再乘以阴影可见度，并沿视线合成云雾；环境光仍是常量近似，没有真实的多次反射。深度测试解决前后遮挡，光照决定表面颜色，两者职责不同。

## 6. 后面主要改哪里

- 摆放或增加物体：修改 `scene.cpp` 中 `makeDemoScene()`，新增 `place(...)` 调用。
- 改轨迹：修改 `cameraAt()`，或向 `Renderer::run()` 传入自己的回调。
- 改表面光照算法：从 `shaders/triangle.frag` 入手。
- 调整云雾：修改 `shaders/atmosphere.glsl`，密度也可在 `scene.hpp` 中修改。
- 当前已加入每帧 UBO、阴影深度采样和简单体积雾；增加表面贴图或计算着色器仍需要扩展 `src/render/`。

程序和 shader 名称继续沿用 triangle，保持既有 VS Code 任务与启动配置可用。

## 7. 构建与检查

在 `my-learn` 目录中：

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
./build/vulkan_triangle
```

也可以按已有的 Ctrl+Shift+B。短时运行使用 `./build/vulkan_triangle --frames 120`。

测试覆盖矩阵约定、网格索引与法线、相机周期和观察目标、轨迹中的深度范围，以及原版 AVE 交换链尺寸与方向策略。测试不需要窗口；实际绘制还需要可用的 Vulkan 驱动和窗口系统。
