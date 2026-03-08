# 编辑器扩展详细实施计划

## 1. 文档目的

本计划只回答一件事：

如何在当前 `OpenGL + ImGui + Scenario` 工程里，按低耦合、可维护、可回退的方式，逐步实现下面四条编辑器能力：

1. `Infinite Grid`
2. `ImGuizmo`
3. `imgui-node-editor`
4. `ImSequencer`

这份文档是后续实施的唯一主计划。当前提交只保留稳定基础，不再一次性把四项能力直接并入默认构建。

## 2. 当前工程基线

### 2.1 已存在的稳定结构

当前稳定主链已经具备：

- `Application`
  - 主循环
  - ImGui begin/end
  - DockSpace Root
  - Scenario 切换
- `EditorContext`
  - 面板共享状态
  - viewport 尺寸 / hovered / focused
  - 已预留 grid / gizmo / node / sequencer 状态入口
- `PanelRegistry`
  - 统一注册与渲染面板
- `ScenarioRegistry`
  - 管理场景生命周期
- `IScenario`
  - 场景统一接口
- `ISceneContent`
  - 场景内容抽象
- `SceneHierarchy / Inspector / RenderDebug / Profiler / AssetBrowser / Scenario`
  - 基础编辑器面板

### 2.2 已经预留的扩展接口

当前代码库里已经有一部分“为后续编辑器工具准备”的结构，这些结构先保留，不代表功能已经默认启用：

- [editor_context.h](/G:/OpenGL/include/engine/editor/editor_context.h)
  - `GridSettings`
  - `GizmoSnapSettings`
  - `gizmoOperation / gizmoMode`
  - `nodeGraph / sequencer`
- [scenario.h](/G:/OpenGL/include/engine/runtime/scenario.h)
  - `canEditTransform`
  - `getNodeTransform`
  - `setNodeTransform`
- [scene_content.h](/G:/OpenGL/include/engine/scene/scene_content.h)
  - transform 编辑默认接口
- [transform.h](/G:/OpenGL/include/engine/scene/transform.h)
  - 平移/旋转/缩放与矩阵互转

这些接口是后续实施的基础，不需要再推倒重来。

### 2.3 当前必须遵守的约束

当前阶段最重要的技术约束是：

- 默认构建必须稳定启动和退出
- 第三方库不能一次性全部并入主工程
- 每一阶段只能恢复一类能力
- 每次恢复都必须有可验证的最小交付

## 3. 设计原则

## 3.1 低耦合原则

编辑器工具不能直接依赖具体场景私有实现。

正确方向：

```text
Panel / Tool
-> EditorContext
-> IScenario
-> ISceneContent / Scene bridge
-> Runtime data
```

错误方向：

```text
ViewportPanel
-> 直接访问 CompositeOutdoorScenario 私有成员
-> 直接改某个 scene content 的容器实现
```

## 3.2 工具与场景解耦

四条主线分成两类：

### A. Viewport 工具

- Grid
- Gizmo

它们应该服务于所有场景，而不是某一个场景。

### B. 编辑器工作台工具

- Node Graph
- Sequencer

它们应该作为独立面板存在，不依赖 viewport 生命周期。

## 3.3 分层策略

后续统一按三层实现：

### Layer 1: Runtime Layer

- 场景
- 渲染
- 资源
- 真实对象数据

### Layer 2: Editor Bridge Layer

- 选中对象
- transform 读写
- graph document
- sequence document

### Layer 3: Editor UI Layer

- viewport overlay
- node graph panel
- sequencer panel
- inspector 编辑器控件

## 4. 第三方库接入策略

## 4.1 库来源

这次需要的第三方库已经具备本地接入条件：

- `ImGuizmo`
- `ImSequencer`
- `imgui-node-editor`

当前 vendoring 目录预期保持：

- `include/vendor/ImGuizmo/`
- `include/vendor/imgui_node_editor/`

## 4.2 接入规则

这次不再使用“全量 glob 把所有 vendor cpp 拉进来”的做法。

必须改成“显式列出需要编译的源文件”。

### 正确做法

在 `CMakeLists.txt` 里按阶段显式列：

#### Phase Gizmo

- `ImGuizmo.cpp`

#### Phase Sequencer

- `ImGuizmo.cpp`
- `ImSequencer.cpp`

#### Phase Node Graph

- `crude_json.cpp`
- `imgui_canvas.cpp`
- `imgui_node_editor.cpp`
- `imgui_node_editor_api.cpp`

### 错误做法

- `include/vendor/ImGuizmo/*.cpp`
- `include/vendor/imgui_node_editor/*.cpp`

原因：

- 一次性引入全部翻译单元会把不必要的代码也带进来
- 出现稳定性问题时无法快速切分
- 很难判断到底是哪一批源文件引发问题

## 4.3 构建开关策略

建议增加 CMake Option：

```cmake
option(EDITOR_ENABLE_GIZMO "Enable ImGuizmo integration" OFF)
option(EDITOR_ENABLE_GRID "Enable viewport grid compositor" OFF)
option(EDITOR_ENABLE_SEQUENCER "Enable ImSequencer panel" OFF)
option(EDITOR_ENABLE_NODE_GRAPH "Enable imgui-node-editor panel" OFF)
```

要求：

- 默认全部 `OFF`
- 单独阶段验证时只打开一项
- 任何新能力引起崩溃时可以立即回退

## 5. 总体实施顺序

严格按下面顺序推进：

1. Phase 0: 稳定基线
2. Phase 1: Gizmo
3. Phase 2: Grid
4. Phase 3: Sequencer
5. Phase 4: Node Graph
6. Phase 5: 数据资产化与统一命令系统

不能跳阶段，也不能重新回到“一次性四项全开”。

## 6. Phase 0: 稳定基线

## 6.1 目标

建立一个“后续所有编辑器扩展都依赖”的稳定底座。

## 6.2 交付内容

- 默认 `Debug` / `Release` 构建可启动
- 默认程序不闪退
- 现有编辑器面板全部正常
- 当前预留接口不影响主流程

## 6.3 代码落点

- [CMakeLists.txt](/G:/OpenGL/CMakeLists.txt)
- [application.cpp](/G:/OpenGL/src/engine/core/application.cpp)
- [editor_context.h](/G:/OpenGL/include/engine/editor/editor_context.h)
- [scenario.h](/G:/OpenGL/include/engine/runtime/scenario.h)
- [scene_content.h](/G:/OpenGL/include/engine/scene/scene_content.h)

## 6.4 验收标准

- 启动后窗口可持续运行
- 场景切换正常
- viewport 正常显示
- 关闭程序不崩

## 7. Phase 1: ImGuizmo

## 7.1 目标

先只实现对象 gizmo 操作，不引入 grid、sequencer、node graph。

## 7.2 为什么先做它

因为 `Gizmo` 是 viewport 编辑的主工具，而且它依赖的第三方最轻，风险最低。

## 7.3 实现范围

### 第一版只做：

- 单对象编辑
- `Translate / Rotate / Scale`
- `Local / World`
- `Snap`
- Inspector 同步
- 快捷键
  - `T` Translate
  - `E` Rotate
  - `R` Scale

### 第一版不做：

- 多选 gizmo
- pivot edit
- parent/local hierarchy transform
- viewport picking
- undo/redo

## 7.4 架构落点

### 运行时桥接

沿用现有接口：

- [scenario.h](/G:/OpenGL/include/engine/runtime/scenario.h)
- [scene_content.h](/G:/OpenGL/include/engine/scene/scene_content.h)

### UI 接入点

- [viewport_panel.cpp](/G:/OpenGL/src/engine/editor/panels/viewport_panel.cpp)
- [inspector_panel.cpp](/G:/OpenGL/src/engine/editor/panels/inspector_panel.cpp)

## 7.5 实施步骤

1. 只把 `ImGuizmo.cpp` 显式加入 CMake
2. 在 `ImGuiLayer::beginFrame()` 后调用 `ImGuizmo::BeginFrame()`
3. 在 `ViewportPanel` 中设置 `ImGuizmo::SetRect`
4. 从 `EditorContext.selectedEntityId` 读取选中对象
5. 通过 `IScenario::getNodeTransform` 获取矩阵
6. `ImGuizmo::Manipulate` 修改矩阵
7. 通过 `IScenario::setNodeTransform` 写回
8. Inspector 继续作为数值编辑入口

## 7.6 验收标准

- 选中对象后 gizmo 正常显示
- 拖动 gizmo 对象位置/旋转/缩放发生变化
- Inspector 数值与 gizmo 同步
- 切换场景不崩
- 关闭程序不崩

## 7.7 风险

- `ImGuizmo` 与多 viewport/docking 坐标系统错位
- 选中对象为不可编辑节点时 gizmo 状态残留

## 7.8 回退策略

- 关闭 `EDITOR_ENABLE_GIZMO`
- 保留 transform bridge，不影响别的功能

## 8. Phase 2: Infinite Grid

## 8.1 目标

在 gizmo 稳定后，再引入 viewport grid。

## 8.2 设计原则

Grid 不是场景内容的一部分，而是编辑器观察辅助。

所以它不能散落在各个 scenario 里实现，而应作为 editor compositor 或 viewport overlay 存在。

## 8.3 分两步实现

### Phase 2A: Overlay Grid

第一版先做最小可用：

- fullscreen quad / shader grid
- 可开关
- 可调 minor / major spacing
- 可调 fade distance
- X/Z 轴高亮

### Phase 2B: Depth-aware Grid

第二版增强：

- 读取 scene depth
- grid 与场景几何深度正确混合
- 后续可复用到 selection outline、camera safe frame、nav aids

## 8.4 实现落点

建议新增：

- `engine/editor/viewport_compositor.*`
- `assets/shaders/editor/viewport_composite.frag`

其中：

- `ViewportCompositor` 只负责 editor 级二次合成
- `Scenario` 继续只负责场景最终输出

## 8.5 EditorContext 增加的状态

沿用已有预留即可：

- `GridSettings.enabled`
- `minorSpacing`
- `majorSpacing`
- `lineOpacity`
- `fadeDistance`

## 8.6 UI 接入点

- `ViewportPanel` 左上工具条
- `Renderer Settings` 或 `Viewport` 叠层控制

## 8.7 验收标准

- Grid 能独立开关
- 调整 spacing / fade 有即时反馈
- 不影响场景原有渲染
- resize 后正常
- 场景切换后正常

## 8.8 风险

- 先做 overlay 版时没有深度遮挡
- 如果直接做 depth-aware 版，可能涉及 render pass 改造过多

## 8.9 推荐顺序

必须先 `Overlay`，再 `Depth-aware`。

## 9. Phase 3: Sequencer

## 9.1 目标

独立接入 `ImSequencer`，先把时间轴工作台建立出来。

## 9.2 定位

这阶段只做“时间轴编辑框架”，不做真正动画系统。

## 9.3 第一版应有能力

- 独立 `Sequencer` 面板
- 轨道列表
- 当前帧
- 可编辑开始/结束帧
- 增删轨
- 选中轨
- 样例轨道类型
  - Transform
  - Visibility
  - Material
  - Camera Cut

## 9.4 数据结构建议

建议新增：

- `engine/editor/sequencer_model.*`

内部拆分：

```text
SequenceDocument
├─ currentFrame
├─ frameRange
├─ selectedTrack
└─ tracks[]
   ├─ id
   ├─ label
   ├─ type
   ├─ startFrame
   └─ endFrame
```

第一版不要直接对接运行时动画，只做编辑文档。

## 9.5 面板接入

新增：

- `SequencerPanel`

布局建议：

- 默认停靠在底部区域
- 与 `Console / Profiler / Render Debug` 同区

## 9.6 验收标准

- 面板可打开关闭
- 时间轴可滚动
- 轨道可编辑
- 新增/删除轨道正常
- 程序不闪退

## 9.7 后续扩展方向

下一阶段再把数据资产化：

- `SequenceAsset`
- `TrackBinding`
- `Channel`
- `Keyframe`

## 10. Phase 4: Node Graph

## 10.1 目标

在 Sequencer 稳定后，单独接入 `imgui-node-editor`。

## 10.2 定位

这阶段只建立“图编辑器框架”，不直接上真正蓝图 VM 或材质编译系统。

## 10.3 第一版应有能力

- 独立 `Node Graph` 面板
- 至少两种 prototype 模式
  - Blueprint Prototype
  - Material Prototype
- 节点拖动
- 画布缩放/平移
- 新建连线
- 删除连线
- 背景菜单
- 文档布局保存

## 10.4 为什么它放在 Sequencer 后面

因为它依赖最多、交互最复杂、构建风险也最高。

必须在前面三阶段稳定后再做。

## 10.5 数据结构建议

建议新增：

- `engine/editor/node_graph_document.*`

内部结构：

```text
NodeGraphDocument
├─ mode
├─ nodes[]
│  ├─ id
│  ├─ title
│  ├─ category
│  ├─ inputs[]
│  └─ outputs[]
└─ links[]
   ├─ id
   ├─ startPinId
   └─ endPinId
```

## 10.6 面板接入

新增：

- `NodeGraphPanel`

默认布局：

- 底部右侧 tab 区
- 与 `Sequencer / Render Debug` 同区

## 10.7 第一版不做

- 蓝图执行系统
- 节点脚本运行时
- 材质编译
- 图资产序列化到正式格式
- 类型自动转换系统

## 10.8 验收标准

- 面板能稳定打开
- 画布可交互
- 节点/连线基本操作可用
- 切换场景不影响 node graph
- 程序启动和退出稳定

## 11. Phase 5: 统一资产化与命令系统

## 11.1 目标

前四阶段完成后，再把四条能力统一到正式数据层。

## 11.2 需要新增的基础设施

- `Selection Service`
- `Command Stack`
- `Undo / Redo`
- `Asset Document Model`
- `Save / Load`

## 11.3 统一数据方向

### Gizmo

- 绑定 scene object transform

### Grid

- 绑定 editor viewport settings

### Sequencer

- 绑定 `SequenceAsset`

### Node Graph

- 绑定 `BlueprintGraphAsset` / `MaterialGraphAsset`

## 12. UI/交互设计建议

## 12.1 Viewport

左上：

- Grid 开关
- Gizmo 模式
- Snap

右上：

- 坐标系
- camera speed
- debug mode

左下：

- 当前选中对象
- transform 摘要

## 12.2 Inspector

统一分块：

- Selection Overview
- Transform
- Rendering
- Scene-specific
- Animation/Sequence Bindings

## 12.3 Node Graph

视觉方向：

- 不做极简灰盒
- 使用深蓝灰底色
- 节点 header 用类型色
- pin 用明确类型色
- blueprint 与 material 两种图风格稍作区分

## 12.4 Sequencer

视觉方向：

- 时间轴重点清晰
- 轨道颜色与对象/类型一致
- 当前帧和选区高亮明显

## 13. 风险清单

## 13.1 构建风险

- vendor 源文件过多导致不稳定
- 第三方源码与当前 ImGui 版本存在兼容问题

解决：

- 显式源文件列表
- 分阶段启用

## 13.2 生命周期风险

- Node Graph / Sequencer 的 editor context 创建与销毁时机不对

解决：

- 不在全局静态区创建
- 不在窗口关闭后访问 ImGui 状态
- 明确 `initialize/shutdown` 顺序

## 13.3 交互风险

- Gizmo 与 camera 输入抢占冲突
- 多 viewport 下 gizmo 坐标错位

解决：

- editor 优先
- 只在 viewport focused/hovered 内启用 gizmo

## 13.4 数据风险

- 不同场景暴露的可编辑对象不一致

解决：

- 统一通过 `IScenario` / `ISceneContent` 暴露

## 14. 每阶段提交策略

每个阶段都必须是独立可提交的。

建议提交拆分：

1. `phase-0-editor-stability`
2. `phase-1-imguizmo`
3. `phase-2-infinite-grid`
4. `phase-3-sequencer`
5. `phase-4-node-graph`
6. `phase-5-asset-documents`

每个提交都必须满足：

- 可编译
- 可运行
- 可回退

## 15. 测试与验收矩阵

每阶段至少做下面检查：

### 启动检查

- 程序可启动
- 程序退出不崩

### 视口检查

- viewport 正常显示
- resize 正常
- docking 后仍正常

### 场景检查

- 切换四个 scenario 不崩
- Render Debug 不受影响

### 交互检查

- 鼠标右键相机正常
- editor 输入不误驱动相机

### 工具检查

- 当前阶段新增能力本身可用

## 16. 本次提交后的建议动作

你这次提交，建议只把它当作：

- 稳定基线提交
- 计划文档提交

不要把它定义为“grid/gizmo/node graph/sequencer 已完成”的提交。

更准确的提交意义应是：

> 为编辑器工具链扩展建立稳定基线和详细实施计划。

## 17. 下一步执行建议

下一步严格按这个顺序：

1. 先提交当前稳定版本 + 文档
2. 我下个回合只做 `Phase 1: ImGuizmo`
3. 验证稳定后再进入 Grid

这是当前风险最低、结构最正确的推进方式。
