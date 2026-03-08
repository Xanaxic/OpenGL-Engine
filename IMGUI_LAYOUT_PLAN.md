# ImGui 编辑器规划

## 1. 文档定位

本文件只定义编辑器宿主层，不再讨论旧 demo 的嵌入式 UI 写法。

前提已经确定：

- 项目只有一个正式入口
- 编辑器是正式宿主
- Viewport 是正式渲染输出
- 不保留 legacy ImGui 逻辑兼容

工程主线、运行时骨架、Scenario 与 RenderPass 拆分，以 [REFACTOR_PLAN.md](REFACTOR_PLAN.md) 为准。

## 2. 设计目标

这套 ImGui 的目标不是“给 OpenGL 例子加几个 slider”，而是直接承担一个轻量渲染引擎工作台的职责。

最终应满足：

- Docking 布局
- 中央视口离屏渲染
- 左侧看结构与资源
- 右侧改属性与渲染参数
- 底部看日志、性能与调试视图
- 顶部切场景、切调试模式、执行工具操作

## 3. 不再保留的旧做法

以下做法明确废弃：

- 在某个 `main_xxx.cpp` 里直接写 ImGui 初始化与每帧 begin/end
- 直接把 OpenGL 内容渲染到默认 Framebuffer，再把 ImGui 叠上去
- 全局锁鼠标，然后试图让 ImGui“凑合能点”
- 每个 scenario 自己定义一套输入抢占规则
- 保留 `gui.h` 这种纯 include 包装头

编辑器层必须由独立模块统一管理，而不是继续以 demo 附属物存在。

## 4. 前置技术决策

### 4.1 必须切到 ImGui Docking 分支

当前标准版 ImGui 不满足宿主需求。

这一步不是可选增强，而是结构前提。

必须完成：

1. 替换 `include/ImGui/` 为 docking 分支版本
2. 同步 backend 文件版本
3. 在 `ImGuiLayer` 中启用 Docking
4. 视情况启用 Viewports

建议初始化：

```cpp
ImGuiIO& io = ImGui::GetIO();
io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
```

多视口不是第一阶段必做，但 Docking 是。

### 4.2 编辑器只能消费离屏结果

正式渲染流程必须是：

```text
Scenario / RenderPasses
-> Viewport RenderTarget
-> ImGui::Image
-> GLFW 默认 Framebuffer 显示 UI 合成结果
```

不允许：

- 场景内容直接画到默认 Framebuffer
- 某个 pass 绕过 Viewport，直接向窗口输出
- Viewport 与业务渲染混用同一套生命周期不明的 FBO

## 5. 编辑器总架构

```text
EditorHost
├─ ImGuiLayer
├─ EditorContext
├─ DockSpaceRoot
├─ MenuBar
├─ Toolbar
├─ PanelRegistry
│  ├─ ViewportPanel
│  ├─ SceneHierarchyPanel
│  ├─ InspectorPanel
│  ├─ AssetBrowserPanel
│  ├─ RendererSettingsPanel
│  ├─ ScenarioPanel
│  ├─ ConsolePanel
│  ├─ ProfilerPanel
│  ├─ RenderDebugPanel
│  └─ ResourceLogPanel
└─ ViewportRenderSurface
```

### 5.1 `ImGuiLayer`

职责：

- 初始化与销毁 ImGui
- 每帧 begin / end
- 建立 DockSpace 根窗口
- 配置样式、字体、backend

### 5.2 `EditorContext`

职责：

- 共享编辑器状态
- 记录活动 scenario
- 记录当前选中对象
- 记录 viewport 焦点、尺寸与调试模式
- 连接 panel 与 runtime
- 持有 editor 对 runtime 的结构化访问入口，而不是让 panel 直接依赖 scenario 私有 ImGui 回调

### 5.3 `PanelRegistry`

职责：

- 管理面板生命周期
- 控制显隐
- 统一渲染顺序

建议接口：

```cpp
class IPanel {
public:
    virtual ~IPanel() = default;
    virtual const char* getName() const = 0;
    virtual void onImGuiRender(EditorContext& ctx) = 0;
};
```

## 6. Viewport 是编辑器核心

### 6.1 基本职责

ViewportPanel 必须负责：

- 显示活动 scenario 的最终渲染结果
- 监听尺寸变化
- 驱动 render target resize
- 标记 focused / hovered 状态
- 提供调试覆盖层

### 6.2 Viewport 渲染链路

推荐流程：

```cpp
ImGui::Begin("Viewport");
ImVec2 size = ImGui::GetContentRegionAvail();
if (size changed) {
    viewportSurface.resize(newWidth, newHeight);
    currentScenario->onResize(newWidth, newHeight);
}

ctx.viewportFocused = ImGui::IsWindowFocused();
ctx.viewportHovered = ImGui::IsWindowHovered();

viewportSurface.bind();
currentScenario->onRender(renderContext);
viewportSurface.unbind();

ImGui::Image(
    (ImTextureID)(uintptr_t)viewportSurface.getColorTexture(),
    size,
    ImVec2(0, 1),
    ImVec2(1, 0)
);
ImGui::End();
```

关键顺序必须固定：

- 先从 Viewport panel 取得本帧可用尺寸
- 若尺寸变化，先 resize `ViewportSurface` 与 Scenario / Pass
- 同一帧内用新尺寸完成离屏渲染
- 最后再把结果提交给 `ImGui::Image`

### 6.3 Viewport 的硬性规则

必须满足：

- scenario 只向 ViewportSurface 输出最终结果
- 中间 pass 可以有自己的 FBO，但不允许直接越过 ViewportSurface 输出
- Viewport 尺寸变化时，Scenario 与相关 RenderPass 必须同步 resize
- 所有与屏幕尺寸相关的常量都必须被动态尺寸替代

## 7. 输入控制规则

这是编辑器最关键的部分之一。

### 7.1 原则

- 编辑器优先于场景
- Viewport 之外的 UI 操作绝不应驱动相机
- 右键自由观察是显式模式，不是默认常驻模式
- 鼠标、键盘、滚轮都必须由统一 `Input` 层协调
- Scenario 不允许各自定义额外的 ImGui 输入豁免规则

### 7.2 明确规则

1. 默认光标模式是 `GLFW_CURSOR_NORMAL`
2. 只有当 Viewport hovered 且按住右键时，才进入自由观察模式
3. 进入自由观察模式时切到 `GLFW_CURSOR_DISABLED`
4. 释放右键立即恢复 `GLFW_CURSOR_NORMAL`
5. `ImGui::GetIO().WantCaptureMouse` 为真时，不转发鼠标与滚轮到场景
6. `ImGui::GetIO().WantCaptureKeyboard` 为真时，不转发键盘到场景
7. Viewport 未 focused 且未 hovered 时，WASD 不驱动相机

建议控制逻辑：

```cpp
void Application::routeSceneInput() {
    ImGuiIO& io = ImGui::GetIO();

    if (io.WantCaptureMouse || io.WantCaptureKeyboard) {
        cameraController.setActive(false);
        window.setCursorMode(CursorMode::Normal);
        return;
    }

    if (!editor.viewportHovered && !editor.viewportFocused) {
        cameraController.setActive(false);
        window.setCursorMode(CursorMode::Normal);
        return;
    }

    if (input.isMouseButtonPressed(MouseButton::Right)) {
        cameraController.setActive(true);
        window.setCursorMode(CursorMode::Disabled);
    } else {
        cameraController.setActive(false);
        window.setCursorMode(CursorMode::Normal);
    }
}
```

## 8. 默认布局

建议采用稳定的三列一底栏布局：

```text
┌─────────────────────────────────────────────────────────────────────┐
│ Menu Bar / Toolbar                                                 │
├───────────────┬───────────────────────────────┬─────────────────────┤
│ Scene         │                               │ Inspector           │
│ Hierarchy     │           Viewport            │ Renderer Settings   │
│ Assets        │                               │ Scenario Controls   │
├───────────────┴───────────────────────────────┴─────────────────────┤
│ Console / Profiler / Render Debug / Resource Log                  │
└─────────────────────────────────────────────────────────────────────┘
```

原则：

- 中央视口永远最大
- 左侧偏组织
- 右侧偏属性
- 底部偏反馈与调试

## 9. 顶部区域

### 9.1 Menu Bar

建议菜单：

- `File`
- `View`
- `Scenario`
- `Renderer`
- `Layout`
- `Tools`

重点动作：

- 切换 scenario
- 重载 shader
- 重置 render targets
- 切换 VSync
- 重置布局

### 9.2 Toolbar

建议提供：

- 当前 scenario 下拉框
- Play / Pause 占位
- 摄像机速度调节
- FPS / Frame Time
- 当前 Viewport 分辨率
- 当前调试视图

## 10. 左侧面板

### 10.1 SceneHierarchyPanel

职责：

- 展示当前 Scene/Scenario 的对象结构
- 支持选中对象
- 支持启用或禁用对象

第一阶段至少要能看到：

- Camera
- Lights
- Skybox / Environment
- Static Models
- Transparent Objects
- Debug Helpers

### 10.2 AssetBrowserPanel

职责：

- 浏览 `assets/` 目录
- 查看 shader、texture、model、scene 资源
- 后续支持拖拽到场景

第一阶段先做浏览与元数据展示，不急着做复杂资产操作。

## 11. 右侧面板

### 11.1 InspectorPanel

职责：

- 根据当前选中对象显示属性
- 编辑相机、灯光、模型与环境参数

### 11.2 RendererSettingsPanel

职责：

- 容纳全局渲染选项
- 不再允许这些参数散落在各 scenario 内部的临时 UI 中

建议分组：

- General
- Shadows
- SSAO
- HDR
- Bloom
- Environment
- Material Debug

### 11.3 ScenarioPanel

职责：

- 展示当前 scenario 的专属控制项
- 避免把所有参数都塞进统一全局面板

这里表达的是“当前场景配置”，不是“旧 demo 参数遗留区”。

额外约束：

- `ScenarioPanel` 读取的是 scenario 暴露出来的结构化状态和命令
- 不保留 `currentScenario->onImGuiRender()` 这类把 ImGui 绘制权直接下放给 scenario 的做法

## 12. 底部面板

### 12.1 ConsolePanel

职责：

- 显示日志
- 区分 Info / Warning / Error
- 支持清空和过滤

统一要求：

- 不再直接依赖散落的 `std::cout`
- 所有运行时输出必须经由 Logger 汇总到 Console

### 12.2 ProfilerPanel

职责：

- 显示 FPS
- 显示帧时间曲线
- 显示 update / render / imgui 耗时

第一版允许只做 CPU 侧统计。

### 12.3 RenderDebugPanel

职责：

- 展示中间纹理与通道结果
- 允许切换 depth、shadow、ssao、brightness、blur 等视图

这个面板直接依赖 pass 体系，因此必须建立在 RenderPass 已抽象之后。

### 12.4 ResourceLogPanel

职责：

- 展示当前已加载 shader、texture、model
- 展示缓存命中与加载失败记录

## 13. 编辑器状态模型

建议集中到 `EditorContext`：

```cpp
struct EditorContext {
    IScenario* activeScenario = nullptr;
    int activeScenarioIndex = -1;

    int selectedEntityId = -1;

    bool viewportFocused = false;
    bool viewportHovered = false;
    int viewportWidth = 1280;
    int viewportHeight = 720;

    bool showConsole = true;
    bool showProfiler = true;
    bool showSceneHierarchy = true;
    bool showInspector = true;
    bool showRendererSettings = true;
    bool showAssetBrowser = true;
    bool showRenderDebug = true;

    bool showWireframe = false;
    bool showGrid = true;
};
```

原则：

- panel 不直接彼此引用
- panel 通过 `EditorContext` 和 runtime service 交互
- scenario 自身状态与 editor 状态分离
- scenario 可以提供 editor 可读写的数据模型，但不能重新拥有 ImGui 生命周期

## 14. 样式方向

这套编辑器应采用稳定、克制、技术感明确的深色风格。

建议方向：

- 深灰或灰蓝背景
- 青蓝作为强调色
- 警告用橙黄
- 错误用红色
- 日志区域可引入等宽字体

重点不是“花哨”，而是：

- 长时间使用不刺眼
- 信息层级清楚
- 调试视图可读

## 15. 分阶段落地方案

## Phase A: ImGui 生命周期正式接管

前提：运行时骨架已建立。

必须完成：

- Docking 分支替换
- `ImGuiLayer` 建立
- `gui.h` 删除
- 主循环中统一管理 begin / end

阶段出口：

- 项目已经只有一个 ImGui 生命周期入口

## Phase B: Viewport 与输入接管

前提：RenderTarget 与 resize 机制已经建立。

必须完成：

- ViewportPanel
- ViewportRenderSurface
- 输入抢占规则落地
- 相机控制只在 Viewport 中激活

阶段出口：

- 可以在 Viewport 中稳定显示场景结果
- 面板拖拽、滚轮、文本输入不会误驱动相机

## Phase C: 基础面板建成

必须完成：

- ConsolePanel
- SceneHierarchyPanel
- InspectorPanel
- RendererSettingsPanel
- ScenarioPanel

阶段出口：

- 编辑器具备基本观察、控制、排障能力

## Phase D: 调试与资源面板完善

必须完成：

- RenderDebugPanel
- AssetBrowserPanel
- ResourceLogPanel
- ProfilerPanel

阶段出口：

- 编辑器成为渲染开发主工作台

## 16. 与主线文档的依赖关系

本计划依赖 [REFACTOR_PLAN.md](REFACTOR_PLAN.md) 中以下阶段先成立：

- 单宿主运行时骨架
- RenderTarget 与 Framebuffer 生命周期
- Pass 体系初步建立
- Paths 与最小 AssetManager 基线
- 单例拆除
- Scenario 系统成立

只有这些条件成立后，ImGui 才能成为正式宿主，而不是新的耦合来源。

## 17. 最终形态

重构完成后，这套 ImGui 应呈现为：

- 左边看场景与资源
- 中间看 Viewport
- 右边改属性与渲染参数
- 底部看日志、性能和通道结果
- 顶部切 scenario 与工具动作

它不再是“某个 demo 的 UI 外挂”，而是整个项目的正式工作界面。
