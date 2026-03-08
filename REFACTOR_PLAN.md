# OpenGL 项目重构总计划

## 1. 文档定位

本文件定义这次重构的唯一主线：

- 不保留 legacy demo 兼容路线
- 不维护多入口并存状态
- 不再以 `main_xxx.cpp` 继续扩展功能
- 目标是直接把项目改造成单宿主、可扩展、可编辑的轻量渲染引擎原型

这不是一次“整理代码”的修补，而是一次明确的大改。

ImGui 编辑器层的布局、面板与交互细节，单独定义在 [IMGUI_LAYOUT_PLAN.md](IMGUI_LAYOUT_PLAN.md)。

## 2. 核心判断

### 2.1 当前项目已经不是一组平级 demo

仓库表面上有多个 `main_xxx.cpp`，但从实际代码结构看，真正承载多数功能的是 `src/main_bloom.cpp`：

- HDR
- Bloom
- CSM
- SSAO
- 视差贴图
- 昼夜循环与天空盒混合

这意味着项目的问题不是“demo 太多”，而是“一个巨型入口已经在代行引擎宿主职责，但没有被抽象出来”。

### 2.2 最终方向不是“保留旧 demo”，而是“抛弃旧入口模型”

从现在开始，旧入口文件只作为拆解参考，不再作为兼容目标。

明确决策：

- 不引入 `BUILD_LEGACY_DEMOS`
- 不维持“新框架 + 老 main 并存”
- 不要求每个旧入口都能继续独立编译运行
- 不为旧调用方式保留临时 API

旧代码存在的意义只有两个：

- 作为功能来源
- 作为视觉与行为对照样本

## 3. 当前系统的真实问题

### 3.1 入口模型错误

当前工程把“功能”建模成多个程序入口，这是最根本的结构错误。

直接后果：

- GLFW/GLAD/输入/时间/相机生命周期重复定义
- 功能之间无法共享统一运行时
- ImGui 无法成为宿主层，只能嵌在某个 demo 里
- 构建系统只能选一个入口“代表全项目”

### 3.2 运行时状态到处是全局和静态对象

当前代码大量依赖：

- 全局 `Camera`
- 全局 `deltaTime`
- 全局回调函数
- `Cube::getInstance(...)`
- `CubeMap::getInstance(...)`

这些写法直接阻断以下能力：

- 视口级输入控制
- 场景切换
- Scenario 切换
- 面板与渲染状态隔离
- 多实例渲染器对象

### 3.3 渲染功能耦合层次混乱

当前代码把以下不同层次混在一起：

- 资源对象：Shader、Texture、Model
- 场景内容：地面、草、窗户、树、天空、太阳
- 渲染通道：阴影、HDR、Bloom、SSAO
- 应用逻辑：输入、时间推进、昼夜循环、UI 调参

这也是为什么 `main_bloom.cpp` 会膨胀成巨型脚本文件。

### 3.4 资源路径和构建基线不可靠

当前工程同时存在以下问题：

- shader loader 硬编码 `./src/shaders/`
- 模型与纹理依赖工作目录恰好是项目根目录
- `main_bloom.cpp` 直接 `#include "glad.c"`
- CMake 只构建一个目标，却把整个仓库伪装成完整项目
- 多个历史文件和 shader 资源并未持续处于受控构建链路

这意味着重构第一步必须先建立可信基线，而不是先抽象。

## 4. 这次重构的硬性原则

### 4.1 只保留一个真正入口

最终只保留：

- `src/main.cpp`

它只负责：

- 创建 `Application`
- 初始化窗口、OpenGL 上下文、输入、时间、日志、资源系统、ImGui
- 运行主循环
- 持有当前编辑器宿主与活动场景

### 4.2 功能不再由“main 文件”表达

旧入口里的功能要被重构为三类对象：

- `Scenario`：表达场景内容与测试配置
- `RenderPass`：表达渲染阶段与后处理阶段
- `Panel`：表达编辑器控制与调试界面

不再允许：

- 为一个视觉效果新建 `main_xxx.cpp`
- 把 HDR、Bloom、CSM 这类渲染特性建模为顶层程序入口

### 4.3 不做 legacy 兼容层

重构过程中允许短期参考旧代码，但不允许设计“过渡 API”专门兼容旧入口。

明确禁止：

- 临时保留单例只为少改调用点
- 额外提供“旧版 shader API”或“旧版 drawSkyBox 调用方式”
- 维持旧 `main_xxx.cpp` 编译通过作为阶段目标

### 4.4 Viewport 是唯一正式渲染输出

重构完成后，项目的正式输出目标不再是 GLFW 默认 Framebuffer，而是编辑器 Viewport 对应的离屏 RenderTarget。

默认 Framebuffer 只承担最终显示角色，不再作为业务渲染主战场。

## 5. 目标架构

```text
Application
├─ Core
│  ├─ Window
│  ├─ Input
│  ├─ Time
│  ├─ Logger
│  ├─ Paths
│  └─ ServiceRegistry
├─ Renderer
│  ├─ Shader
│  ├─ Texture
│  ├─ Mesh
│  ├─ Model
│  ├─ Primitives
│  ├─ RenderTarget
│  ├─ Framebuffer
│  ├─ RenderPass
│  ├─ SceneRenderer
│  ├─ EnvironmentRenderer
│  ├─ ShadowPass
│  ├─ SsaoPass
│  ├─ HdrPass
│  └─ BloomPass
├─ Scene
│  ├─ Scene
│  ├─ Entity
│  ├─ Transform
│  ├─ CameraComponent
│  ├─ LightComponent
│  ├─ MeshRendererComponent
│  └─ EnvironmentState
├─ Runtime
│  ├─ Scenario
│  ├─ ScenarioRegistry
│  ├─ MaterialLabScenario
│  ├─ ShadowScenario
│  └─ CompositeOutdoorScenario
└─ Editor
   ├─ ImGuiLayer
   ├─ EditorContext
   ├─ ViewportPanel
   ├─ ConsolePanel
   ├─ SceneHierarchyPanel
   ├─ InspectorPanel
   ├─ RendererSettingsPanel
   └─ RenderDebugPanel
```

## 6. 关键设计决策

### 6.1 顶层切换对象叫 Scenario，不再叫 demo

本项目里的顶层切换对象，不应该再叫“某个效果 demo”，而应该叫 `Scenario`。

原因：

- HDR、Bloom、SSAO、CSM 是渲染通道，不是顶层世界
- 法线贴图、视差贴图更像材质实验模式，不是完整应用
- 顶层切换对象应该描述“当前跑的场景组合与渲染配置”

建议定义：

```cpp
class IScenario {
public:
    virtual ~IScenario() = default;
    virtual const char* getName() const = 0;
    virtual void onAttach() = 0;
    virtual void onDetach() = 0;
    virtual void onUpdate(float deltaTime) = 0;
    virtual void onRender(RenderContext& context) = 0;
    virtual void onResize(int width, int height) = 0;
};
```

### 6.2 Pass 是一等公民

以下内容必须独立成 pass，而不是留在 main 里串 OpenGL 调用：

- ShadowPass
- SsaoPass
- HdrPass
- BloomPass
- FinalCompositePass

建议渲染顺序：

```text
Scene Setup
-> ShadowPass
-> Geometry / Main Scene Pass
-> SsaoPass
-> Lighting / Composite Pass
-> HdrPass
-> BloomPass
-> Final Composite
-> Viewport Output
```

Pass 之间的连接也必须是显式的。

不允许长期依赖：

- 通过全局变量传递上一通道结果
- 在某个 pass 内直接偷读另一个 pass 的私有 FBO
- 用“先调用谁后调用谁”的隐式顺序代替输入输出声明

### 6.3 旧 `main_bloom.cpp` 的正确去向

`main_bloom.cpp` 不再被理解为 “Bloom Demo”，而应被视为：

- 当前功能最完整的 outdoor composite scenario 原型

重构目标不是把它原样保留，而是把它拆为：

- 一个 `CompositeOutdoorScenario`
- 若干可组合 `RenderPass`
- 若干面板参数绑定

### 6.4 `scene_Painter` 和 `cubemap_painter` 不做软迁移，直接拆

不做保守重命名，不做外壳转发，不做兼容层。

直接目标：

- `scene_Painter` 删除
- `cubemap_painter` 删除

拆分后的新职责：

- `SceneRenderer`
- `TransparentRenderer`
- `EnvironmentRenderer`
- `SunRenderer`
- `OutdoorSceneContent`

### 6.5 Shader 系统直接合并

`shader` 与 `shader_m` 没有继续并存的价值。

明确决策：

- 删除 `shader_m.h/.cpp`
- 删除 `sModel::Shader`
- 统一为单一 `Shader`
- geometry shader 参数保留为可选项

### 6.6 资源根目录统一切换到 `assets`

最终目录目标：

```text
assets/
  shaders/
  models/
  textures/
  materials/
  scenes/
```

明确决策：

- `res/` 迁移为 `assets/`
- `src/shaders/` 迁移为 `assets/shaders/`
- 所有路径都通过 `Paths` 或 `AssetManager` 解析
- 禁止在业务代码中手写 `./src/shaders/`、`res/...`

## 7. 不再采纳的旧方案

以下做法本计划明确废弃：

- 旧入口保留过渡期
- `BUILD_LEGACY_DEMOS` 编译开关
- 单例先留着，后面再拆
- 先上 Scenario，再补 Framebuffer 生命周期
- 先做 ImGui 面板，再回头整理输入和渲染输出

这些路线的问题是：

- 会在错误抽象上继续投资
- 会把坏状态传播到新架构
- 会让编辑器宿主建立在不稳定运行时之上

## 8. 旧代码归宿矩阵

这一节不讨论“是否保留”，只讨论“拆完之后放到哪里”。

### 8.1 入口文件归宿

| 当前文件 | 最终状态 | 归宿/替代物 | 处理原则 |
| --- | --- | --- | --- |
| `src/main_bloom.cpp` | 删除 | `CompositeOutdoorScenario` + `ShadowPass` + `SsaoPass` + `HdrPass` + `BloomPass` | 作为主要拆解对象 |
| `src/main_csm.cpp` | 删除 | `ShadowScenario` 的参考来源 | 只保留功能，不保留入口 |
| `src/main_hdr.cpp` | 删除 | `PostProcessScenario` + `HdrPass` | 抽取 HDR 流程 |
| `src/main_shadowmap.cpp` | 删除 | `ShadowScenario` + `PointShadowPass` | 抽取点光阴影流程 |
| `src/shadow.cpp` | 删除 | `ShadowScenario` + `PointShadowPass` 的参考来源 | 作为历史阴影入口一并收口 |
| `src/main_dispmap.cpp` | 删除 | `MaterialLabScenario` | 抽取视差材质实验 |
| `src/main_normal_map.cpp` | 删除 | `MaterialLabScenario` | 抽取法线材质实验 |
| `src/main_uniform buffer.cpp` | 删除 | 后续 `RendererDebugScenario` 或测试面板 | 只保留知识点，不保留入口 |
| `src/main.cpp` | 重建 | 新宿主入口 | 不继承旧逻辑 |
| `src/main_pbrlighting.cpp` | 删除 | 暂无 | 空文件无保留意义 |
| `backup.cpp` | 移出主线 | `archive/` 或删除 | 不允许留在根目录 |

### 8.2 关键类归宿

| 当前对象 | 当前问题 | 最终归宿 |
| --- | --- | --- |
| `Cube` | 单例、职责混合、隐式绘制顺序 | `OutdoorSceneContent` + `SceneRenderer` + `TransparentRenderer` |
| `CubeMap` | 单例、环境与对象绘制混杂、资源生命周期错误 | `EnvironmentRenderer` + `SunRenderer` |
| `Basic::Shader` | 路径硬编码、命名空间多余 | `Shader` |
| `sModel::Shader` | 与 `Basic::Shader` 重复 | 删除并合并到 `Shader` |
| `gui.h` | 无业务价值 | 删除 |

### 8.3 shader 资源归宿

| 当前目录 | 最终目录 | 处理原则 |
| --- | --- | --- |
| `src/shaders/10.*` | `assets/shaders/shadow/`、`assets/shaders/post_process/` | 按用途重命名 |
| `src/shaders/6.*` | `assets/shaders/post_process/` | 按 HDR 语义重命名 |
| `src/shaders/7.*` | `assets/shaders/post_process/` | 归入 Bloom 模糊流程 |
| `src/shaders/skybox.*`、`sunShader.*` | `assets/shaders/environment/` | 按环境渲染整理 |
| `Vertex_*.shader`、`Frag_*.shader` | `assets/shaders/scene/` | 摆脱教程遗留命名 |

## 9. 首批核心接口约束

这一节定义重构过程中必须尽早稳定下来的接口边界，避免每做一阶段就重新推翻一遍。

### 9.1 `Application`

建议最小接口：

```cpp
class Application {
public:
  void initialize();
  void run();
  void shutdown();

  Window& getWindow();
  Input& getInput();
  Time& getTime();
  EditorHost& getEditor();
  ScenarioRegistry& getScenarioRegistry();

private:
  void beginFrame();
  void update();
  void render();
  void endFrame();
  void handleResize(int width, int height);
};
```

约束：

- `Application` 是唯一驱动主循环的对象
- 任何 Scenario 不得直接调用 `glfwPollEvents()`、`glfwSwapBuffers()`
- Resize 事件只能由宿主分发，不能由各模块各自注册 GLFW callback

### 9.2 `IRenderPass`

建议最小接口：

```cpp
class IRenderPass {
public:
  virtual ~IRenderPass() = default;
  virtual const char* getName() const = 0;
  virtual void initialize(int width, int height) = 0;
  virtual void resize(int width, int height) = 0;
  virtual void execute(RenderContext& context) = 0;
  virtual const PassIODeclaration& getIODeclaration() const = 0;
  virtual const std::vector<PassDebugView>& getDebugViews() const = 0;
  virtual void shutdown() = 0;
};
```

约束：

- 每个 pass 必须拥有明确的输入、输出和中间资源
- 每个 pass 必须可以单独 resize
- 每个 pass 必须可以被 RenderDebugPanel 观察
- `getIODeclaration()` 至少要声明本 pass 消费和产出的资源槽位
- `getDebugViews()` 至少要暴露可命名的调试纹理或缓冲结果，避免调试面板硬编码 pass 私有对象

### 9.3 `RenderContext`

建议职责：

- 存放当前 Scene
- 存放当前 Camera 与 Viewport 尺寸
- 提供按名称访问的共享纹理、UBO、RenderTarget 入口
- 提供调试标记与统计计数
- 作为 pass 之间传递显式资源的唯一共享面

禁止事项：

- 在 `RenderContext` 中塞入业务逻辑
- 在 `RenderContext` 中直接持有 ImGui 控件状态

### 9.4 `Paths` 与 `AssetManager`

建议最小接口：

```cpp
class Paths {
public:
  static std::filesystem::path projectRoot();
  static std::filesystem::path assetsRoot();
  static std::filesystem::path shader(std::string_view relativePath);
  static std::filesystem::path texture(std::string_view relativePath);
  static std::filesystem::path model(std::string_view relativePath);
};

class AssetManager {
public:
  Shader& loadShader(std::string_view key, const ShaderDescriptor& desc);
  Texture2D& loadTexture(std::string_view key, const TextureDescriptor& desc);
  Model& loadModel(std::string_view key, const ModelDescriptor& desc);
};
```

约束：

- 所有资源加载必须经由 `Paths` 或 `AssetManager`
- 业务代码中不允许出现 `res/...`、`src/shaders/...` 字面路径
- `Paths` 必须在早期落地，`AssetManager` 至少要提供最小缓存和失败日志基线，不能拖到 editor 接入后再补

### 9.5 `IScenario`

除了前面定义的接口，还要明确它的职责边界：

- Scenario 负责组织 Scene、Pass 集合和专属调参状态
- Scenario 不负责窗口生命周期
- Scenario 不直接创建 ImGui 上下文
- Scenario 不自己抢占原始输入
- Scenario 不直接输出 ImGui 控件
- scenario 专属控制项必须以结构化状态和命令的形式暴露给 `ScenarioPanel`，而不是保留 `onImGuiRender()` 这类回调

## 10. 新的分阶段实施方案

下面的阶段计划不再是概念层描述，而是按“建什么文件、删什么文件、完成什么替换”来定义。

## Phase 0: 拆掉错误基线

目标：把仓库变成一个明确进入大改状态、且构建链真实可控的工程。

### 10.0.1 必删项

- `src/main_pbrlighting.cpp`
- 根目录 `backup.cpp` 或迁至 `archive/`
- `main_bloom.cpp` 中的 `#include "glad.c"`

### 10.0.2 必改项

- `src/main_uniform buffer.cpp` 重命名为无空格文件名
- 修正 shader 文件名中的空格与拼写问题
- 修正缺失 shader 资源引用，不能再让入口引用不存在的文件
- 清除 CMake 里的全局 warning suppression

### 10.0.3 必建立的清单文件

建议新增：

- `docs/source_inventory.md`
- `docs/shader_inventory.md`
- `docs/asset_migration_map.md`

这些文件至少应记录：

- 当前有哪些源文件仍有保留价值
- 哪些 shader 已被代码引用
- 哪些资源会迁移到 `assets/`

### 10.0.4 CMake 调整目标

本阶段不要求完成最终库化，但至少要做到：

- 只有一个受支持的可执行目标
- `glad.c` 只编译一次
- 输出目录统一
- 资源复制逻辑明确
- 编译错误和 warning 真实暴露

### 10.0.5 阶段出口

必须同时满足：

- 仓库里不存在“受支持但不在构建链”的顶层入口
- 主构建链至少能稳定生成一个可执行程序
- shader/asset 缺失问题不再潜伏

## Phase 1: 建立单宿主运行时骨架

目标：创建真正的宿主程序，而不是继续改造旧 main。

### 10.1.1 计划新增文件

建议新增：

- `include/engine/core/application.h`
- `include/engine/core/window.h`
- `include/engine/core/input.h`
- `include/engine/core/time.h`
- `include/engine/core/logger.h`
- `include/engine/core/paths.h`
- `include/engine/runtime/camera_controller.h`
- `src/engine/core/application.cpp`
- `src/engine/core/window.cpp`
- `src/engine/core/input.cpp`
- `src/engine/core/time.cpp`
- `src/engine/core/logger.cpp`
- `src/engine/core/paths.cpp`
- `src/engine/runtime/camera_controller.cpp`
- `src/main.cpp`

### 10.1.2 旧代码迁移动作

从各旧入口中抽走以下重复逻辑：

- GLFW 初始化
- GLAD 初始化
- 窗口创建
- framebuffer callback
- mouse callback
- scroll callback
- processInput
- deltaTime / lastFrame 计算

### 10.1.3 输入层明确职责

`Input` 必须负责：

- 键盘状态
- 鼠标位置与 delta
- 鼠标按钮状态
- 滚轮增量
- 当前是否允许场景接管输入

### 10.1.4 这一阶段禁止做的事

- 不要引入 Scenario 切换
- 不要引入复杂 Pass
- 不要在这个阶段开始拆 SceneRenderer

本阶段只解决“谁拥有窗口与主循环”的问题。

### 10.1.5 阶段出口

必须同时满足：

- 新 `src/main.cpp` 已成为唯一入口
- 不再有全局 `Camera`、全局时间变量、全局回调函数作为宿主骨架
- 可以运行一个空白渲染循环并接入基础 ImGui 生命周期

## Phase 2: 建立 RenderTarget、Pass 与最小资源基础设施

目标：先把最容易反复推倒重写的渲染生命周期稳定下来。

### 10.2.1 计划新增文件

建议新增：

- `include/engine/renderer/render_target.h`
- `include/engine/renderer/framebuffer.h`
- `include/engine/renderer/render_context.h`
- `include/engine/renderer/render_pass.h`
- `include/engine/renderer/primitives.h`
- `include/engine/asset/asset_manager.h`
- `src/engine/renderer/render_target.cpp`
- `src/engine/renderer/framebuffer.cpp`
- `src/engine/renderer/render_context.cpp`
- `src/engine/renderer/primitives.cpp`
- `src/engine/asset/asset_manager.cpp`

### 10.2.2 `Primitives` 的迁移来源

优先抽取：

- `renderQuad()`
- `renderCube()`
- 其他可复用的屏幕四边形和立方体几何

迁移来源主要是：

- `main_bloom.cpp`
- `main_csm.cpp`
- `main_hdr.cpp`
- `main_dispmap.cpp`

### 10.2.3 第一批 pass 建议只做骨架

这阶段不要求把所有 pass 一次性完成，但至少要先搭出空骨架：

- `ShadowPass`
- `SsaoPass`
- `HdrPass`
- `BloomPass`

每个骨架至少实现：

- initialize
- resize
- io declaration
- debug view registration
- shutdown

### 10.2.4 最小资源基线也要在这一阶段建立

至少完成：

- `Paths` 接管 shader、texture、model 的根路径解析
- `AssetManager` 接管第一版 shader / texture / model 缓存
- 统一加载失败日志，避免继续用散落的 `std::cout`
- 为后续 `Scenario`、`SceneRenderer`、`RenderDebugPanel` 提供统一资源入口

### 10.2.5 Viewport 对接要求

从这一阶段开始，所有渲染代码都必须接受动态宽高输入。

禁止继续保留：

- 1920x1080 硬编码 FBO 创建逻辑
- 通过全局 `SCR_WIDTH`、`SCR_HEIGHT` 控制所有通道尺寸

### 10.2.6 阶段出口

必须同时满足：

- 存在统一的离屏渲染目标抽象
- 任何一个 pass 都可以被 resize
- Viewport 面板接入所需的底层能力已经齐备
- 资源路径解析和最小缓存能力已经可供新架构直接使用

## Phase 3: 拆除单例并重建场景内容层

目标：彻底替换当前最污染架构的 `Cube` 和 `CubeMap`。

### 10.3.1 计划新增文件

建议新增：

- `include/engine/scene/outdoor_scene_content.h`
- `include/engine/renderer/scene_renderer.h`
- `include/engine/renderer/transparent_renderer.h`
- `include/engine/renderer/environment_renderer.h`
- `include/engine/renderer/sun_renderer.h`
- `src/engine/scene/outdoor_scene_content.cpp`
- `src/engine/renderer/scene_renderer.cpp`
- `src/engine/renderer/transparent_renderer.cpp`
- `src/engine/renderer/environment_renderer.cpp`
- `src/engine/renderer/sun_renderer.cpp`

### 10.3.2 明确拆分规则

`Cube` 中的数据拆分：

- 物体位置数组 -> `OutdoorSceneContent`
- 纹理资源 -> `AssetManager` + `OutdoorSceneContent` 的显式引用
- 光照 uniform 设置 -> `SceneRenderer`
- 透明物排序 -> `TransparentRenderer`

`CubeMap` 中的数据拆分：

- 多时段 cubemap 纹理 -> `EnvironmentRenderer`
- 太阳 billboard -> `SunRenderer`
- 反射/折射对象演示 -> 移回具体 Scenario

### 10.3.3 删除目标

本阶段完成后应删除：

- `scene_Painter.h`
- `scene_Painter.cpp`
- `cubemap_painter.h`
- `cubemap_painter.cpp`

### 10.3.4 阶段出口

必须同时满足：

- 不存在 `getInstance()` 驱动的渲染主对象
- 不存在依赖调用顺序的隐式场景渲染逻辑
- 环境渲染、透明渲染、场景渲染已经职责分离

## Phase 4: 引入 Scenario 系统并重组功能表达方式

目标：正式用 Scenario 表达顶层运行模式。

### 10.4.1 计划新增文件

建议新增：

- `include/engine/runtime/scenario.h`
- `include/engine/runtime/scenario_registry.h`
- `include/engine/runtime/composite_outdoor_scenario.h`
- `include/engine/runtime/material_lab_scenario.h`
- `include/engine/runtime/shadow_scenario.h`
- `include/engine/runtime/post_process_scenario.h`
- `src/engine/runtime/scenario_registry.cpp`
- `src/engine/runtime/composite_outdoor_scenario.cpp`
- `src/engine/runtime/material_lab_scenario.cpp`
- `src/engine/runtime/shadow_scenario.cpp`
- `src/engine/runtime/post_process_scenario.cpp`

### 10.4.2 Scenario 内部组织方式

每个 Scenario 应至少持有：

- 一个 Scene 或 SceneFixture
- 一组 RenderPass
- 一组调试参数
- 一组 editor 暴露状态和命令

不应持有：

- GLFWwindow 原始控制权
- ImGui context 生命周期
- 全局静态资源句柄
- 面向 ImGui 的直接绘制回调

### 10.4.3 旧 demo 到新 scenario 的映射细节

`CompositeOutdoorScenario`：

- 继承 `main_bloom.cpp` 的大部分世界内容
- 组合 CSM、SSAO、HDR、Bloom、昼夜环境

`MaterialLabScenario`：

- 吸收 `main_normal_map.cpp`
- 吸收 `main_dispmap.cpp`
- 后续可接 PBR 材质实验

`ShadowScenario`：

- 吸收 `main_shadowmap.cpp`
- 吸收 `main_csm.cpp` 中阴影调试思路

`PostProcessScenario`：

- 吸收 `main_hdr.cpp`
- 吸收 Bloom 后处理链调试入口

### 10.4.4 阶段出口

必须同时满足：

- 顶层切换已经通过 `ScenarioRegistry` 完成
- 旧 demo 内容已被重新表达为场景加 pass 的组合
- 新增功能的入口形式只能是 Scenario 或 Pass

## Phase 5: 编辑器化接入

目标：把 runtime 彻底挂到编辑器宿主下。

### 10.5.1 计划新增文件

建议新增：

- `include/engine/editor/imgui_layer.h`
- `include/engine/editor/editor_context.h`
- `include/engine/editor/panel_registry.h`
- `include/engine/editor/panels/viewport_panel.h`
- `include/engine/editor/panels/console_panel.h`
- `include/engine/editor/panels/scene_hierarchy_panel.h`
- `include/engine/editor/panels/inspector_panel.h`
- `include/engine/editor/panels/renderer_settings_panel.h`
- `include/engine/editor/panels/render_debug_panel.h`
- `src/engine/editor/...`

### 10.5.2 第一批必须接入的能力

- DockSpace
- Viewport
- Console
- RendererSettings
- RenderDebug

### 10.5.3 阶段出口

必须同时满足：

- 编辑器成为正式宿主
- 场景输入只通过 Viewport 生效
- RenderPass 中间结果可以在调试面板中可视化

## Phase 6: Scene 与 Asset 系统稳定化

目标：把当前 runtime 从“能跑”推进到“可维护、可扩展”。

### 10.6.1 Scene 方向

第一版不强求完整 ECS，但至少应具备：

- 明确的相机对象
- 明确的灯光对象
- 明确的环境状态对象
- 明确的渲染对象集合

### 10.6.2 Asset 方向

在 Phase 2 最小资源基线之上继续完善：

- 更稳定的 Shader 缓存
- 更稳定的 Texture 缓存
- 更稳定的 Model 缓存
- 资源元数据与 editor 展示所需索引
- 统一资源 key 规则
- 热重载或失效重建策略的预留点

### 10.6.3 阶段出口

必须同时满足：

- 场景数据可被编辑器读取
- 资源系统已具备去重和统一路径解析能力
- 新增 scenario 不再需要复制资源加载代码

## 11. 文件与目录重组目标

```text
include/
  engine/
    core/
    renderer/
    runtime/
    scene/
    editor/
    asset/

src/
  engine/
    core/
    renderer/
    runtime/
    scene/
    editor/
    asset/
  app/
  main.cpp

assets/
  shaders/
  models/
  textures/
  materials/
  scenes/

archive/
docs/
third_party/
```

## 12. 验收标准

每个阶段都必须满足以下原则：

- 可编译
- 可运行
- 输出路径明确
- GPU 资源生命周期明确
- 输入归属明确
- Viewport 尺寸变化行为明确

额外要求：

- 不以“旧 demo 还能跑”作为验收成功条件
- 不以“暂时兼容旧接口”作为阶段完成条件
- 不允许跨阶段积压未验证的大块重构

## 13. 本次重构的边界

本轮不做：

- 完整 ECS
- 脚本系统
- 序列化大一统
- 复杂 RenderGraph
- 异步资源加载
- 关卡编辑器完整工作流

原因不是这些不重要，而是当前首先缺的是：

- 正确宿主
- 正确渲染生命周期
- 正确对象所有权
- 正确编辑器挂接点

## 14. 与 ImGui 文档的关系

本文件定义的是：

- 单宿主架构
- 场景与 pass 组织方式
- 目录与模块边界
- 重构顺序

而 [IMGUI_LAYOUT_PLAN.md](IMGUI_LAYOUT_PLAN.md) 只负责：

- Docking 布局
- Viewport 机制
- Panel 体系
- 编辑器交互规则

ImGui 文档必须建立在本主线之上，不能反向决定运行时结构。
