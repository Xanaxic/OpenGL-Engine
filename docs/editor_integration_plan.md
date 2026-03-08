# 编辑器扩展阶段计划

## 目标

先保证工程稳定可运行，再分阶段接入你要的三条编辑器主线：

1. `Infinite Grid`
2. `Gizmo`
3. `Node Graph / Sequencer`

这次排查已经证明，直接把第三方工具链一次性并入主工程风险太高，所以后续必须按阶段推进，而不是一口气全挂进运行时。

## 当前结论

- 当前主程序必须先保持可运行
- 新接入的编辑器工具链模块存在早期进程稳定性问题
- 因此这些模块暂时不进入默认构建
- 架构文档保留，后续按阶段逐步恢复

## Phase 1: 稳定基础运行

目标：

- 主程序稳定启动
- 现有 Docking 编辑器正常工作
- Viewport / Inspector / Scene Hierarchy / Render Debug 不闪退

交付：

- 清理不稳定的第三方接入
- 保留现有场景与编辑器框架
- 确认 Debug 构建可正常运行

## Phase 2: 只接入 ImGuizmo

目标：

- 只做 `ImGuizmo`
- 不同时接 node editor / sequencer
- 先保证 viewport 内对象操纵完全稳定

约束：

- 只编译 `ImGuizmo.cpp`
- 不把 `ImSequencer.cpp`、其他扩展 cpp 混进默认构建
- 先不做 editor composite pass

交付：

- 选中对象
- `Translate / Rotate / Scale`
- `Local / World`
- `Snap`
- Inspector 与 Gizmo 同步

## Phase 3: 接入 Infinite Grid

目标：

- 在 Gizmo 稳定后单独接入 grid
- 先做最小可用版，再做深度感知版

建议顺序：

1. 先做 viewport overlay grid
2. 再做 depth-aware composition

交付：

- Grid 开关
- 主/次网格间距
- Fade 距离
- 坐标轴强调色

## Phase 4: 单独接入 Sequencer

目标：

- 只接 `ImSequencer`
- 不与 node editor 同时恢复

交付：

- 独立 Sequencer 面板
- 可编辑样例轨道
- 后续对接 transform / material / camera cut

## Phase 5: 单独接入 Node Graph

目标：

- 单独验证 `imgui-node-editor`
- 先只做 prototype graph，不做业务资产系统

交付：

- Blueprint Prototype
- Material Prototype
- 节点拖拽 / 连线 / 删除 / 背景菜单

## Phase 6: 统一资产化

目标：

- 把 Gizmo / Sequencer / Graph 接到真正的数据模型

交付方向：

- Scene 选择与 transform 服务
- SequenceAsset
- BlueprintGraphAsset
- MaterialGraphAsset
- Undo / Redo

## 执行原则

- 每一阶段都必须先保证程序可运行
- 每次只恢复一类第三方能力
- 新模块默认不直接进入主循环，先做隔离验证
- 先稳定，再扩功能

## 下一步建议

如果按正确顺序推进，下一步应该是：

1. 保持当前可运行版本
2. 只恢复 `ImGuizmo`
3. 我先做一个最小、可验证、可回退的 `Gizmo` 集成提交

这样风险最低，也最符合你要的“结构性、可维护性、低耦合”。
