# 编辑器工具链设计与落地说明

## 1. 目标

本轮改造把编辑器从“场景预览 + 基础面板”升级为更接近正式 DCC / 引擎工作台的形态，重点落在四件事：

1. `Viewport` 具备可开关的 `Infinite Grid`
2. `Viewport` 集成可实际操作对象的 `ImGuizmo`
3. 新增基于 `imgui-node-editor` 的 `Node Graph` 面板，为蓝图/材质图做前置骨架
4. 新增基于 `ImSequencer` 的 `Sequencer` 面板，为后续动画、事件轨、材质参数轨做时间轴入口

这四项都要求遵循同一个原则：

- 编辑器状态集中管理
- 场景编辑能力通过抽象接口暴露
- 第三方库最小范围 vendoring
- 不把编辑器逻辑硬塞进每个 scenario

## 2. 当前实现概览

### 2.1 新增模块

- `engine/editor/viewport_compositor.*`
  - 负责把场景最终输出再做一次编辑器级合成
  - 当前承担 `Infinite Grid` 叠加
- `engine/editor/node_graph_document.*`
  - 封装 `imgui-node-editor`
  - 当前提供 Blueprint Prototype / Material Prototype 两套示例图
- `engine/editor/sequencer_model.*`
  - 封装 `ImSequencer::SequenceInterface`
  - 当前提供可编辑的样例轨道数据
- `engine/scene/transform.*`
  - 统一维护 `translation / rotation / scale` 与矩阵互转

### 2.2 新增面板

- `Node Graph`
- `Sequencer`

它们默认进入 DockSpace，用户可以重排布局，但默认会和底部调试工作区放在同一区域，保持“中间看场景、下方做图和时间轴”的工作流。

### 2.3 第三方接入策略

依赖以 vendoring 方式放在：

- `include/vendor/ImGuizmo/`
- `include/vendor/imgui_node_editor/`

这样做的理由：

- 不污染已有 `include/ImGui/`
- 不要求立即引入子模块管理
- 后续要升级版本时边界清晰
- 当前 CMake 只需要显式增加 vendor 源文件与 include path

## 3. Infinite Grid 设计

### 3.1 设计目标

Grid 不应该让每个 scenario 单独实现，否则会出现三个问题：

1. 每个场景都要重复写一遍
2. Grid 会和场景渲染耦合
3. 后续如果改视觉风格，需要全场景同步调整

因此当前实现把 Grid 放进 `ViewportCompositor`。

### 3.2 当前渲染链路

```text
Scenario
-> RenderContext.finalOutputTexture
-> ViewportCompositor
   -> scene color copy
   -> infinite grid overlay
-> EditorContext.viewportTexture
-> ViewportPanel::ImGui::Image
```

这样做的结果是：

- 场景继续只关心自己的最终画面
- 编辑器叠加效果集中在一个位置维护
- 未来继续叠加选中描边、相机安全框、导航辅助等都可以复用这层

### 3.3 当前 Grid 能力

当前已经支持：

- 开关
- Minor / Major 间距调节
- Fade 距离调节
- X/Z 轴强调色
- fullscreen shader 生成的无穷平面观感

当前限制：

- 还是编辑器级颜色合成，不是深度感知版本
- 也就是说，Grid 当前不会被场景几何体深度正确遮挡

这是有意的阶段性取舍。先把工具链结构做对，再把深度感知版加上。

### 3.4 下一阶段建议

下一阶段建议补一个 depth-aware editor composition：

```text
Scene Color + Scene Depth
-> Editor Composite Pass
-> Grid 根据深度决定遮挡与混合
```

完成后可以得到更接近 Unreal / Unity Scene View 的效果。

## 4. Gizmo 设计

### 4.1 核心原则

Gizmo 不应直接操作某个具体场景类的私有数据，而应通过统一接口访问：

- `IScenario::canEditTransform`
- `IScenario::getNodeTransform`
- `IScenario::setNodeTransform`

这层接口再由 `scene_content` 实现。

### 4.2 为什么这样拆

这样拆的直接收益：

- `ViewportPanel` 不需要知道 Outdoor / Shadow / MaterialLab 的内部结构
- `InspectorPanel` 和 `ViewportPanel` 都能复用同一套 transform 数据
- 以后切到 ECS，也只需要改 scenario/content 内部适配层

### 4.3 当前对象编辑范围

当前已支持编辑的对象：

- `Composite Outdoor`
  - 多个 block / glass panel / tree / shrub
- `Material Lab`
  - material quad
  - key light position
- `Post Process`
  - floor
  - 3 个 HDR cube
- `Shadow Study`
  - ground
  - 4 个 shadow cube

### 4.4 当前交互方式

在 `Viewport` 中：

- 通过 `Scene Hierarchy` 选择对象
- `ImGuizmo` 在视口内出现
- 支持 `Translate / Rotate / Scale`
- 支持 `Local / World`
- 支持 Snap
- 快捷键：
  - `T` Translate
  - `E` Rotate
  - `R` Scale
  - `G` Grid On/Off

在 `Inspector` 中：

- 选中对象后会出现 Transform 区块
- `Position / Rotation / Scale` 可直接数值编辑
- 与 Gizmo 共享同一套 transform 数据

### 4.5 当前限制

当前对象选择仍主要来自 `Scene Hierarchy`。

还没有做：

- Viewport 点击 picking
- 多选
- 本地/世界空间切换时的高级约束
- Pivot / Center / Parent Space

这些不属于这轮的最小可用范围，但架构已经预留。

## 5. Node Graph 设计

### 5.1 选型理由

本轮选择的是 `imgui-node-editor`，而不是自己画一套简化节点 UI。

原因很明确：

- 它本来就是为 Blueprint 风格编辑器准备的
- 节点拖拽、缩放、连接、选择这些基础交互都成熟
- 样式默认就偏 UE 蓝图方向
- 后续扩成行为图、材质图、渲染流程图都更自然

### 5.2 当前实现定位

当前不是“完整蓝图系统”，而是“可工作的编辑器骨架”。

当前已经具备：

- 独立 `Node Graph` 面板
- Blueprint Prototype / Material Prototype 双模式
- 节点拖动
- 连线显示
- 新建连线
- 删除连线
- 背景右键菜单
- 内容聚焦
- layout 保存

### 5.3 为什么不是直接做业务蓝图

因为真正的蓝图/材质图至少要先定义：

- 节点类型系统
- pin 类型系统
- 类型兼容与转换规则
- 资源序列化格式
- 运行时求值或编译链路

这些在当前代码库里还没有基础设施。

所以这轮工作正确的做法是先把编辑器画布、文档对象、交互方式、样式方向和面板布局定下来。

## 6. Sequencer 设计

### 6.1 当前定位

`Sequencer` 当前已经不是空壳，而是可编辑样例时间轴：

- 可以拖动轨道起止帧
- 可以增加 / 删除 / 复制轨道
- 有播放头、可见帧范围、选中项状态

### 6.2 当前轨道类型

样例中已经预留：

- `Transform`
- `Visibility`
- `Material`
- `Camera Cut`

这是有意为未来做扩展的最小集合。

### 6.3 后续建议的数据结构

真正落地时建议分三层：

1. `SequenceAsset`
   - 序列本体
   - 帧率、长度、子轨集合
2. `Track`
   - 绑定对象
   - track 类型
   - channel 集合
3. `Channel`
   - 实际 key 数据
   - float / bool / enum / event / transform component

当前 `SequencerModel` 已经在 UI 层验证了时间轴交互，后续把底层数据换成真正资产即可。

## 7. 场景数据如何暴露给编辑器

### 7.1 当前方案

`scene_content` 现在除原有能力外，新增：

- `canEditTransform`
- `getNodeTransform`
- `setNodeTransform`

这意味着场景内容要自己决定：

- 哪些节点对编辑器可见
- 哪些节点能编辑 transform
- transform 修改后如何影响实际渲染

### 7.2 优点

- 编辑器层没有场景私有类型依赖
- scenario 仍是 runtime 与 editor 之间的边界
- 同一个场景节点可以被 hierarchy / inspector / gizmo 三处复用

### 7.3 未来迁移方向

如果以后引入 ECS，建议改成：

```text
EditorPanel
-> IScenario / IEditorSceneBridge
-> Scene Selection / Entity Query / Transform Service
-> ECS
```

这样可以做到最小迁移成本。

## 8. UI 布局与视觉策略

### 8.1 当前布局思路

仍保持：

- 左侧：结构与资源
- 中间：Viewport
- 右侧：属性与场景控制
- 底部：Console / Profiler / Render Debug / Node Graph / Sequencer

### 8.2 当前视觉重点

- 视口工具条悬浮在左上，降低切换成本
- 统计信息做成次级浮层，不压主画面
- Node Graph 与 Sequencer 都默认落到底部工作区，便于和 Console/RenderDebug 联动

### 8.3 后续视觉优化建议

- 给 Node Graph 增加自定义 pin shape 和 node header icon
- 给 Sequencer 增加轨道分组、颜色图例、播放控制
- 给 Viewport 工具条增加图标按钮和 transform coordinate readout

## 9. 当前已知限制

1. Infinite Grid 目前不是深度感知版
2. 选中仍依赖 `Scene Hierarchy`，还没有 Viewport picking
3. Node Graph 当前是 prototype document，不是业务图资产
4. Sequencer 当前是 prototype timeline，不是序列资产系统
5. 没有把 transform 修改写回磁盘或场景文件

这些限制都属于“下一层能力”，不是结构问题。

## 10. 推荐下一阶段任务

建议按这个顺序推进：

1. `Viewport Picking`
   - 屏幕坐标选中对象
   - 支持 hover 高亮
2. `Depth-aware Grid / Outline Composite`
   - 让 Grid 和选中描边都进入统一 editor composition
3. `Blueprint/Material Asset Schema`
   - 节点类型注册
   - pin 类型兼容
   - 图资产序列化
4. `SequenceAsset`
   - 轨道资产化
   - channel 化
   - 与对象属性绑定
5. `Undo/Redo`
   - transform、node graph、sequencer 三套交互统一进 command stack

## 11. 本轮改造的判断标准

如果用一句话概括这轮工作的标准，不是“把几个 demo 控件接进来”，而是：

> 把 viewport 编辑、图编辑、时间轴编辑三条主线先用低耦合结构接进当前引擎骨架里。

这一步做对了，后面的蓝图、材质、序列和可视化工具就都有落点了。
