# Nova Engine — 轻量化 3D 游戏引擎架构设计与开发路线

> **文档定位**：本文件是引擎整体架构设计与分阶段开发计划的唯一主线文档。
> 编辑器 UI 布局细节见 `IMGUI_LAYOUT_PLAN.md`；历史重构记录见 `REFACTOR_PLAN.md`。

---

## 目录

- [1. 愿景与定位](#1-愿景与定位)
- [2. 现状评估](#2-现状评估)
- [3. 技术栈选型](#3-技术栈选型)
- [4. 目标架构总览](#4-目标架构总览)
- [5. 模块详细设计](#5-模块详细设计)
- [6. 目标目录结构](#6-目标目录结构)
- [7. 开发路线（分阶段）](#7-开发路线分阶段)
- [8. 里程碑与验收标准](#8-里程碑与验收标准)
- [9. 风险与缓解策略](#9-风险与缓解策略)
- [10. 约束与原则](#10-约束与原则)
- [11. Phase 0 落地任务单](#11-phase-0-落地任务单)

---

## 1. 愿景与定位

### 1.1 目标

构建一个**轻量化、现代化、高度模块化**的 3D 游戏引擎，具备以下核心能力：

- 多后端渲染（OpenGL 4.6 → Vulkan 1.3 → D3D12）
- 内置编辑器（地图编辑、地形生成、海洋系统、材质编辑、动画编排）
- ECS 架构驱动的运行时
- Lua 脚本 + 可视化蓝图
- 物理仿真（Jolt Physics）
- AI 系统（行为树 + 状态机）
- Shader 可视化编辑器
- 热加载（资产 + 脚本 + Shader）

### 1.2 不做什么

| 不做 | 原因 |
|------|------|
| 完整的网络多人同步框架 | 轻量引擎优先离线/单机，后期可加 |
| 完整的动画重定向/IK 系统 | 初期只做骨骼动画回放 + 蒙太奇 |
| 完整的 UI 框架（游戏内 HUD） | 依赖第三方或后期追加 |
| 移动端/主机平台适配 | 初期仅 Windows Desktop |
| 内置音频引擎 | 使用 miniaudio/FMOD 等中间件 |

### 1.3 设计哲学

```
可用 > 完美    模块化 > 单体    数据驱动 > 硬编码    渐进式 > 一步到位
```

---

## 2. 现状评估

### 2.1 当前项目已有的能力

| 模块 | 状态 | 质量 |
|------|------|------|
| 核心循环（Application/Window/Input/Time） | ✅ 已实现 | 良好，命名空间清晰 |
| Scenario/SceneContent 场景模型 | ✅ 4 种场景 | 良好，但非 ECS |
| 延迟渲染 G-Buffer | ✅ 已实现 | 可复用 |
| CSM 级联阴影 | ✅ 已实现 | 可复用 |
| 点光源阴影 | ✅ 已实现 | 可复用 |
| SSAO | ✅ 已实现 | 可复用 |
| HDR + Bloom + Tone Mapping | ✅ 已实现 | 可复用 |
| RenderContext 数据总线 | ✅ 已实现 | 设计优秀，可直接沿用 |
| Pass I/O 声明式系统 | ✅ 已实现 | 扩展为 Render Graph 基础 |
| AssetManager 资产缓存 | ✅ 基础实现 | 需要扩展到更多资产类型 |
| ImGui 编辑器（11 个面板） | ✅ 骨架完成 | 良好，面板注册模式可扩展 |
| ImGuizmo 变换编辑 | ✅ 已实现 | 可直接沿用 |
| Undo/Redo 命令栈 | ⚠️ 骨架 | 仅 Transform，需扩展 |
| 蓝图节点编辑器 | ⚠️ 原型 | UI 层有，无后端 VM |
| Sequencer 时间线 | ⚠️ 原型 | UI 层有，未绑定运行时 |

### 2.2 缺失的关键系统

| 系统 | 优先级 | 备注 |
|------|--------|------|
| 渲染硬件抽象层 (RHI) | P0 | 多后端必需 |
| ECS 框架 | P0 | 运行时核心 |
| 场景序列化 | P0 | 无法保存/加载任何东西 |
| 物理引擎集成 | P1 | Jolt Physics |
| 脚本系统 (Lua) | P1 | 游戏逻辑层 |
| 地形系统 | P1 | 地图编辑器的核心 |
| 骨骼动画 | P1 | 角色驱动 |
| AI 系统 | P2 | 行为树 + FSM |
| 蓝图 VM | P2 | 可视化脚本后端 |
| 海洋系统 | P2 | 环境特效 |
| Shader 编辑器 | P2 | 材质工作流 |
| 音频系统 | P3 | 可用第三方 |
| 热加载 | P1 | 开发效率关键 |
| **资产管线（引擎专属格式）** | **P0-P2** | **最大盲区——无离线编译、无引擎格式、无 UUID 引用，当前直接加载源文件** |
| 裁剪系统 (Frustum/Occlusion) | P2 | 物体量上去后帧率直接崩 |
| 通用 LOD 系统 (非地形) | P2 | 网格/材质/植被都需要距离 LOD |
| 光照架构 (Clustered/Tiled) | P3 | 多光源场景必需，当前只有单方向光 + 单点光 |
| 输入动作映射 (Input Action) | P1 | "Jump" → Space/手柄A，游戏必备抽象层 |
| 固定时间步 (Fixed Timestep) | P1 | 物理模拟正确性前提，不解耦会帧率依赖 |
| 后处理体积 (Post-Process Volume) | P3 | 空间化后处理切换（进入水下/洞穴等） |
| 配置/设置系统 | P1 | 图形质量预设、键位绑定、引擎参数持久化 |

### 2.3 需要改造的部分

1. **窗口层**：GLFW → SDL3（更好的平台抽象、手柄支持、音频设备枚举）
2. **Camera 类**：遗留设计，需要纳入 ECS 作为 Component
3. **Shader 类**：当前直接绑定 OpenGL，需要放到 RHI 后面
4. **Model/Mesh 类**：当前直接持有 OpenGL 资源，需要走 RHI 抽象
5. **Scenario 系统**：过渡到 ECS 后，Scenario 退化为 "场景预设/模板"
6. **FBO/RenderTarget**：当前直接创建 OpenGL 对象，需要经过 RHI

---

## 3. 技术栈选型

### 3.1 核心依赖

| 用途 | 库 | 版本/分支 | 理由 |
|------|----|-----------|------|
| 窗口/输入/平台 | **SDL3** | 3.x | 比 GLFW 更完整的平台抽象，手柄/触控/音频枚举，并且原生面向未来多后端 |
| 数学库 | **GLM** | 1.0+ | 已在用，继续沿用 |
| 3D 模型加载 | **Assimp** | 5.3+ | 已在用，支持格式广 |
| 图片加载 | **stb_image** | 现有 | 已在用 |
| 编辑器 UI | **ImGui** (Docking) | latest | 已在用，切 Docking 分支 |
| 物理引擎 | **Jolt Physics** | 5.0+ | 现代 C++ 物理引擎，性能优异，API 友好 |
| ECS | **EnTT** | 3.13+ | 单头文件，性能顶尖，社区活跃 |
| 脚本语言 | **Lua 5.4** + **sol2** | latest | 轻量嵌入，sol2 提供类型安全绑定 |
| 序列化 | **nlohmann/json** + **cereal** | latest | JSON 人读，binary 高效 |
| 音频 | **miniaudio** | latest | 零依赖，跨平台 |
| 日志 | **spdlog** | 1.12+ | 高性能格式化日志 |
| 文件监控 | **efsw** | latest | 跨平台文件变更监控（热加载） |
| GPU 纹理压缩 | **KTX-Software** | latest | GPU 纹理格式支持 |
| 噪声生成 | **FastNoise2** | latest | 地形/海洋程序化生成 |

### 3.2 图形 API 后端

| 阶段 | API | 备注 |
|------|-----|------|
| Phase 1-3 | OpenGL 4.6 | 当前主后端，DSA 风格重写 |
| Phase 4 | Vulkan 1.3 | 第二后端，RHI 验证 |
| Phase 5+ | D3D12 | 第三后端，Windows 原生 |

### 3.3 构建系统

| 工具 | 用途 |
|------|------|
| **CMake 3.21+** | 主构建系统 |
| **vcpkg** 或 **CPM.cmake** | 包管理，解决手动 lib 管理的问题 |
| **Ninja** | 构建后端（比 MSBuild 快） |

---

## 4. 目标架构总览

### 4.1 层次架构图

```
┌─────────────────────────────────────────────────────────┐
│                     Editor Layer                         │
│  ImGui ∙ Viewport ∙ Scene Editor ∙ Terrain Editor       │
│  Asset Browser ∙ Shader Editor ∙ Blueprint ∙ Sequencer  │
├─────────────────────────────────────────────────────────┤
│                   Scripting Layer                         │
│         Lua VM ∙ Blueprint VM ∙ Hot Reload               │
├─────────────────────────────────────────────────────────┤
│                    Game Framework                         │
│     AI (BT+FSM) ∙ Animation ∙ Audio ∙ Navigation        │
├─────────────────────────────────────────────────────────┤
│                    Scene / World                          │
│   ECS (EnTT) ∙ Transform Hierarchy ∙ Scene Graph        │
│   Prefab ∙ Serialization ∙ World Partition               │
├─────────────────────────────────────────────────────────┤
│                   Renderer                                │
│  Render Graph ∙ Material System ∙ Lighting               │
│  Shadow ∙ Post-Process ∙ Terrain ∙ Ocean ∙ Particles    │
├─────────────────────────────────────────────────────────┤
│              Rendering Hardware Interface (RHI)           │
│         OpenGL 4.6 │ Vulkan 1.3 │ D3D12                  │
├─────────────────────────────────────────────────────────┤
│                   Resource Layer                          │
│  Asset Manager ∙ Virtual Filesystem ∙ Async Loading      │
│  Shader Compiler ∙ Texture Importer ∙ Model Importer     │
├─────────────────────────────────────────────────────────┤
│                    Platform Layer                         │
│  SDL3 Window ∙ Input ∙ Filesystem ∙ Threading ∙ Timer    │
├─────────────────────────────────────────────────────────┤
│                     Core Layer                            │
│  Memory ∙ Allocators ∙ Containers ∙ Math ∙ Logger        │
│  Event Bus ∙ Job System ∙ Profiler ∙ Reflection          │
└─────────────────────────────────────────────────────────┘
```

### 4.2 数据流

```
                  ┌──────────────┐
                  │  Asset Files │
                  │ (disk/pack)  │
                  └──────┬───────┘
                         │ async load
                  ┌──────▼───────┐
                  │ Asset Manager │ ─── hot reload notify ──▶ File Watcher
                  └──────┬───────┘
                         │ resources
          ┌──────────────┼──────────────┐
          ▼              ▼              ▼
   ┌─────────┐   ┌─────────┐   ┌──────────┐
   │   ECS   │   │Materials│   │  Shaders │
   │ World   │   │ Library │   │ (compiled)│
   └────┬────┘   └────┬────┘   └─────┬────┘
        │              │              │
        ▼              ▼              ▼
   ┌─────────────────────────────────────┐
   │          Render Graph               │
   │  (declares passes, connects I/O)    │
   └──────────────┬──────────────────────┘
                  │ executes via
                  ▼
   ┌─────────────────────────────────────┐
   │              RHI                     │
   │   OpenGL │ Vulkan │ D3D12           │
   └──────────────┬──────────────────────┘
                  │
                  ▼
          ┌──────────────┐
          │   Swapchain  │
          │  (SDL3 窗口)  │
          └──────────────┘
```

---

## 5. 模块详细设计

### 5.1 Core Layer — 核心基础设施

```
engine/core/
├── types.h              // 基础类型别名 (u8, u32, f32, etc.)
├── assert.h             // 断言宏，编辑器/发布双模式
├── memory/
│   ├── allocator.h      // 分配器接口
│   ├── linear_allocator.h
│   ├── pool_allocator.h
│   └── stack_allocator.h
├── containers/
│   ├── sparse_set.h     // ECS 底层
│   └── ring_buffer.h    // 日志/事件缓冲
├── math/
│   ├── math_types.h     // glm 包装 + 半精度
│   ├── noise.h          // FastNoise2 接口
│   ├── frustum.h        // 视锥裁剪
│   └── bvh.h            // 包围盒层次
├── events/
│   ├── event_bus.h      // 类型安全事件发布/订阅
│   └── event_types.h    // 窗口/输入/场景/渲染事件定义
├── jobs/
│   ├── job_system.h     // 任务并行调度
│   └── task_graph.h     // 有向无环图任务依赖
├── profiler/
│   ├── profiler.h       // 标记采样式性能分析
│   └── gpu_profiler.h   // GPU 时间戳查询
├── reflection/
│   ├── type_registry.h  // 运行时类型信息
│   ├── property.h       // 反射属性（Inspector 驱动）
│   └── serializable.h   // 序列化特征标记
└── logger.h             // spdlog 封装
```

**关键设计决策**：

- **反射系统**：轻量化，用宏 + 模板注册属性，不做完整 RTTI。主要驱动 Inspector 面板和序列化。
- **事件总线**：基于类型擦除的 pub/sub，替代当前的直接调用耦合。
- **Job System**：基于 work-stealing 的线程池，为渲染准备、物理计算、资产加载提供并行能力。

```cpp
// 反射注册示例
NOVA_REFLECT(TransformComponent)
    NOVA_PROPERTY(position, "Position", PropertyFlags::Editable)
    NOVA_PROPERTY(rotation, "Rotation", PropertyFlags::Editable)
    NOVA_PROPERTY(scale,    "Scale",    PropertyFlags::Editable)
NOVA_REFLECT_END()
```

### 5.2 Platform Layer — 平台抽象

```
engine/platform/
├── platform.h           // 平台检测宏
├── window.h             // 窗口接口（SDL3 实现）
├── input.h              // 输入状态查询 + 事件
├── input_codes.h        // 统一键码/鼠标码/手柄码
├── file_system.h        // 虚拟文件系统
├── file_watcher.h       // 文件变更监控（efsw 封装）
├── timer.h              // 高精度计时
├── time_step.h          // 固定时间步调度器（物理/脚本 fixed dt + 渲染 variable dt）
├── thread.h             // 线程原语封装
└── clipboard.h          // 剪贴板操作
```

**SDL3 迁移计划**：

1. 保留 `Window` 接口不变，内部实现从 GLFW 切到 SDL3
2. 输入系统重写：SDL_Event 驱动，支持手柄热插拔
3. SDL3 的 OpenGL/Vulkan 窗口与 Surface 接口天然支持多后端

### 5.3 RHI — 渲染硬件接口

```
engine/rhi/
├── rhi.h                // 统一入口
├── rhi_types.h          // 枚举/格式/状态定义
├── rhi_device.h         // 逻辑设备接口
├── rhi_command_list.h   // 命令列表/命令缓冲
├── rhi_pipeline.h       // 管线状态对象 (PSO)
├── rhi_buffer.h         // Vertex/Index/Uniform/Storage Buffer
├── rhi_texture.h        // 纹理/采样器
├── rhi_shader.h         // 着色器模块
├── rhi_framebuffer.h    // 帧缓冲/渲染目标
├── rhi_swapchain.h      // 交换链
├── rhi_descriptor.h     // 描述符集/绑定组
│
├── opengl/              // OpenGL 4.6 后端实现
│   ├── gl_device.h/cpp
│   ├── gl_command_list.h/cpp
│   ├── gl_pipeline.h/cpp
│   ├── gl_buffer.h/cpp
│   ├── gl_texture.h/cpp
│   ├── gl_shader.h/cpp
│   └── gl_swapchain.h/cpp
│
├── vulkan/              // Vulkan 后端 (Phase 4)
│   └── ...
│
└── d3d12/               // D3D12 后端 (Phase 5+)
    └── ...
```

**RHI 接口核心抽象**：

```cpp
// 设备接口
class IRHIDevice {
public:
    virtual ~IRHIDevice() = default;
    virtual RHIBufferHandle    createBuffer(const BufferDesc&) = 0;
    virtual RHITextureHandle   createTexture(const TextureDesc&) = 0;
    virtual RHIShaderHandle    createShader(const ShaderDesc&) = 0;
    virtual RHIPipelineHandle  createPipeline(const PipelineDesc&) = 0;
    virtual RHIFramebufferHandle createFramebuffer(const FramebufferDesc&) = 0;
    virtual RHICommandList*    createCommandList() = 0;
    virtual void               submitCommandList(RHICommandList*) = 0;
    virtual void               present() = 0;
};

// 命令列表接口
class IRHICommandList {
public:
    virtual void beginRenderPass(const RenderPassDesc&) = 0;
    virtual void endRenderPass() = 0;
    virtual void bindPipeline(RHIPipelineHandle) = 0;
    virtual void bindDescriptorSet(uint32_t set, RHIDescriptorSetHandle) = 0;
    virtual void bindVertexBuffer(RHIBufferHandle, uint32_t binding) = 0;
    virtual void bindIndexBuffer(RHIBufferHandle, IndexType) = 0;
    virtual void drawIndexed(uint32_t indexCount, uint32_t instanceCount,
                             uint32_t firstIndex, int32_t vertexOffset,
                             uint32_t firstInstance) = 0;
    virtual void dispatch(uint32_t x, uint32_t y, uint32_t z) = 0;
    virtual void copyTexture(RHITextureHandle src, RHITextureHandle dst) = 0;
    // ...
};
```

**迁移策略**：先用 RHI 包装当前 OpenGL 调用，保证视觉不变；然后逐步实现 Vulkan 后端。

### 5.4 Render Graph — 渲染图

```
engine/renderer/
├── render_graph/
│   ├── render_graph.h       // 图构建 + 编译 + 执行
│   ├── render_pass_node.h   // 渲染通道节点
│   ├── resource_node.h      // 虚拟资源节点
│   └── pass_builder.h       // 通道注册 DSL
```

将当前 Scenario 内的手工 pass 序列，升级为声明式渲染图：

```cpp
// 渲染图声明示例
void buildRenderGraph(RenderGraph& graph, const SceneData& scene) {

    auto gbuffer = graph.addPass("GBuffer", [&](PassBuilder& builder) {
        builder.writeColor("GNormal", TextureFormat::RGBA16F);
        builder.writeColor("GAlbedo", TextureFormat::RGBA8);
        builder.writeDepth("GDepth", TextureFormat::D32F);
        return [=](RHICommandList& cmd) { /* draw scene geometry */ };
    });

    auto shadow = graph.addPass("CascadeShadow", [&](PassBuilder& builder) {
        builder.writeDepth("ShadowCascades", TextureFormat::D32F, /*layers=*/4);
        return [=](RHICommandList& cmd) { /* draw shadow casters */ };
    });

    auto ssao = graph.addPass("SSAO", [&](PassBuilder& builder) {
        builder.readTexture("GNormal");
        builder.readTexture("GDepth");
        builder.writeColor("SSAOTexture", TextureFormat::R8);
        return [=](RHICommandList& cmd) { /* compute SSAO */ };
    });

    auto lighting = graph.addPass("DeferredLighting", [&](PassBuilder& builder) {
        builder.readTexture("GNormal");
        builder.readTexture("GAlbedo");
        builder.readTexture("GDepth");
        builder.readTexture("ShadowCascades");
        builder.readTexture("SSAOTexture");
        builder.writeColor("HDRScene", TextureFormat::RGBA16F);
        return [=](RHICommandList& cmd) { /* deferred lighting compute */ };
    });

    // ... bloom, tonemap, final composite
    graph.compile();
    graph.execute(rhiDevice);
}
```

**优势**：自动资源生命周期管理、自动 barrier 插入（Vulkan/D3D12）、pass 裁剪（未使用的 pass 自动跳过）。

### 5.5 Material System — 材质系统

```
engine/renderer/material/
├── material.h               // 材质实例（参数值 + 管线状态）
├── material_template.h      // 材质模板（shader + 参数声明）
├── material_parameter.h     // 参数类型（Float, Vec3, Texture, etc.）
├── shader_library.h         // 着色器库 + 变体管理
├── shader_compiler.h        // GLSL/HLSL → SPIR-V 编译（glslang/DXC）
└── shader_permutation.h     // 特性宏排列组合
```

```
Material Template (e.g., "PBR_Standard")
├── Shader Source (vertex + fragment)
├── Parameter Declarations:
│   ├── albedo_color   : Vec4 = (1,1,1,1)
│   ├── metallic       : Float = 0.0
│   ├── roughness      : Float = 0.5
│   ├── albedo_map     : Texture2D = white
│   ├── normal_map     : Texture2D = flat_normal
│   └── ...
├── Render State:
│   ├── blend_mode     : Opaque / Transparent / Masked
│   ├── cull_mode      : Back / Front / None
│   └── depth_write    : true / false
└── Permutations:
    ├── HAS_NORMAL_MAP
    ├── HAS_EMISSIVE
    └── USE_PARALLAX
```

### 5.6 ECS — 实体组件系统

```
engine/ecs/
├── world.h              // EnTT registry 封装 + 系统调度
├── entity.h             // Entity handle 包装
├── components/
│   ├── transform.h      // 位置/旋转/缩放 + 层级
│   ├── mesh_renderer.h  // 网格 + 材质引用
│   ├── camera.h         // 相机参数
│   ├── light.h          // 方向光/点光/聚光
│   ├── rigidbody.h      // 物理刚体
│   ├── collider.h       // 碰撞体形状
│   ├── script.h         // Lua 脚本绑定
│   ├── animator.h       // 动画状态
│   ├── audio_source.h   // 音频源
│   ├── terrain.h        // 地形组件
│   ├── ocean.h          // 海洋组件
│   ├── particle_emitter.h
│   └── ai_agent.h       // AI 代理
├── systems/
│   ├── transform_system.h    // 层级变换传播
│   ├── render_system.h       // 提取可渲染物体到渲染队列
│   ├── physics_system.h      // Jolt 同步
│   ├── script_system.h       // Lua tick
│   ├── animation_system.h    // 骨骼动画更新
│   ├── audio_system.h        // 空间音频更新
│   ├── ai_system.h           // 行为树/FSM 驱动
│   ├── terrain_system.h      // LOD + 流式加载
│   ├── particle_system.h     // 粒子模拟
│   ├── culling_system.h      // 视锥裁剪 + 遮挡裁剪
│   └── lod_system.h          // 网格 LOD 选择（距离/屏幕占比）
└── prefab.h             // 预制体序列化/实例化
```

**与现有 Scenario 的过渡**：

```
Phase 1-2: Scenario + SceneContent 继续工作
Phase 3:   引入 EnTT World，Scenario 调用 World 代替手工管理
Phase 4:   Scenario 退化为 "场景模板"，运行时纯 ECS
```

### 5.7 Scene System — 场景管理

```
engine/scene/
├── scene.h              // 场景 = World + 环境设置 + 渲染配置
├── scene_serializer.h   // JSON / Binary 场景序列化
├── scene_manager.h      // 场景加载/卸载/切换
├── prefab_manager.h     // 预制体库
└── world_partition.h    // 大世界流式分区（后期）
```

**场景文件格式 (.nova)**：
```json
{
  "version": "1.0",
  "name": "MyScene",
  "environment": {
    "skybox": "uuid:b2c4e6f8-1a3b-5c7d-9e0f-a1b2c3d4e5f6",
    "ambient_color": [0.1, 0.1, 0.15],
    "sun_direction": [-0.5, -1.0, -0.3],
    "sun_color": [1.0, 0.95, 0.9],
    "time_of_day": 0.45,
    "fog_density": 0.002
  },
  "entities": [
    {
      "uuid": "e1f2a3b4-5c6d-7e8f-9a0b-c1d2e3f4a5b6",
      "name": "tree_01",
      "components": {
        "Transform": { "position": [10, 0, 5], "rotation": [0, 45, 0], "scale": [1, 1, 1] },
        "MeshRenderer": {
          "mesh": "uuid:a3f8c1e0-7b2d-4f1a-9c3e-5d6a7b8c9d0e",
          "material": "uuid:f0e1d2c3-b4a5-9687-7869-5a4b3c2d1e0f"
        },
        "Rigidbody": { "type": "static" },
        "Collider": { "shape": "capsule", "radius": 0.5, "height": 3.0 }
      }
    }
  ]
}
```

> **关键**：场景内所有资产引用都走 UUID，不写路径。移动/重命名文件不会打断引用。

### 5.8 Physics — 物理系统

```
engine/physics/
├── physics_world.h      // Jolt PhysicsSystem 封装
├── physics_types.h      // 碰撞形状/材质/层定义
├── physics_debug.h      // 调试可视化（线框）
├── raycast.h            // 射线/形状投射查询
└── character_controller.h // 角色控制器
```

**Jolt 集成策略**：

```cpp
class PhysicsSystem {
    JPH::PhysicsSystem       joltSystem;
    JPH::TempAllocatorImpl   tempAllocator;
    JPH::JobSystemThreadPool jobSystem;

    void syncFromECS(World& world);   // ECS Transform → Jolt Body
    void step(float dt);              // Jolt 模拟步进
    void syncToECS(World& world);     // Jolt Body → ECS Transform
};
```

### 5.9 Scripting — 脚本系统

```
engine/scripting/
├── lua/
│   ├── lua_vm.h             // Lua 虚拟机管理（sol2 封装）
│   ├── lua_bindings.h       // 引擎 API 绑定注册
│   ├── lua_script_asset.h   // 脚本资产类型
│   └── lua_component.h      // 脚本组件
├── blueprint/
│   ├── blueprint_vm.h       // 蓝图虚拟机
│   ├── blueprint_graph.h    // 蓝图图结构
│   ├── blueprint_node.h     // 节点基类
│   ├── blueprint_pin.h      // 引脚类型系统
│   ├── blueprint_compiler.h // 图 → 字节码编译
│   └── nodes/               // 内置节点库
│       ├── math_nodes.h
│       ├── flow_nodes.h     // Branch, Sequence, ForLoop
│       ├── event_nodes.h    // OnBeginPlay, OnTick, OnCollision
│       ├── entity_nodes.h   // GetComponent, SetTransform
│       └── physics_nodes.h  // AddForce, Raycast
└── hot_reload/
    ├── hot_reload_manager.h // 文件监控 + 重载调度
    └── reloadable.h         // 可热加载资产标记
```

**Lua 脚本示例**：
```lua
-- scripts/enemy_patrol.lua
local Enemy = {}

function Enemy:on_begin_play()
    self.patrol_points = self:get_component("PatrolRoute").points
    self.current_index = 1
    self.speed = 3.0
end

function Enemy:on_update(dt)
    local target = self.patrol_points[self.current_index]
    local pos = self:get_transform().position
    local dir = (target - pos):normalized()
    self:set_velocity(dir * self.speed)

    if (target - pos):length() < 0.5 then
        self.current_index = (self.current_index % #self.patrol_points) + 1
    end
end

return Enemy
```

**热加载流程**：
```
efsw 检测文件变更
  → HotReloadManager 收到通知
    → 判断资产类型（Shader / Lua / Texture / Material）
      → 调用对应 Importer 重新加载
        → 通知依赖方刷新引用
          → 编辑器 Console 输出重载日志
```

### 5.10 AI System — AI 系统

```
engine/ai/
├── state_machine/
│   ├── fsm.h               // 有限状态机
│   ├── state.h             // 状态基类
│   └── transition.h        // 转换条件
├── behavior_tree/
│   ├── behavior_tree.h     // 行为树运行时
│   ├── bt_node.h           // 节点基类
│   ├── bt_builder.h        // 构建器 DSL
│   ├── composites/         // Sequence, Selector, Parallel
│   ├── decorators/         // Inverter, Repeater, Cooldown
│   └── actions/            // MoveTo, Attack, Wait, PlayAnimation
├── blackboard.h            // 共享数据黑板
└── navigation/
    ├── navmesh.h            // 导航网格（Recast/Detour 集成）
    └── pathfinder.h         // A* 寻路查询
```

### 5.11 Terrain & Ocean — 地形与海洋

```
engine/terrain/
├── terrain.h                // 地形组件总控
├── heightmap.h              // 高度图生成/导入
├── terrain_renderer.h       // LOD 渲染（Clipmap / CDLOD）
├── terrain_brush.h          // 编辑画笔（高度/纹理/草/树）
├── terrain_material.h       // 多纹理混合（Splatmap）
├── vegetation.h             // 植被散布 + GPU Instancing
├── erosion.h                // 水力/热力侵蚀模拟
└── terrain_collision.h      // 高度图碰撞数据

engine/ocean/
├── ocean.h                  // 海洋组件总控
├── ocean_spectrum.h         // Phillips / JONSWAP 频谱
├── ocean_fft.h              // GPU FFT 波浪模拟
├── ocean_renderer.h         // 投影网格 / Screen-Space 网格
├── ocean_foam.h             // 泡沫/折线/飞沫
└── underwater.h             // 水下后处理效果
```

**地形生成管线**：
```
Noise (FastNoise2) → Base Heightmap
  → Erosion Simulation → Eroded Heightmap
    → Normal Map 计算
      → Splatmap 自动生成（按高度/坡度分配纹理）
        → 植被散布（密度图 + 规则）
          → LOD Mesh 生成（Clipmap）
```

**海洋渲染管线**：
```
Phillips Spectrum → Frequency Domain
  → Inverse FFT → Displacement Map (3 channels: x, y, z)
    → Normal Map 计算
      → Jacobian → Foam Mask
        → Projected Grid Rendering
          → Subsurface Scattering + Fresnel + Reflection
```

### 5.12 Animation — 动画系统

```
engine/animation/
├── skeleton.h               // 骨骼层次
├── animation_clip.h         // 动画片段数据
├── animation_player.h       // 片段回放
├── animation_blend_tree.h   // 混合树（1D/2D Blend Space）
├── animation_state_machine.h // 动画状态机
├── animation_montage.h      // 蒙太奇（插入式动画）
└── skinning.h               // GPU 蒙皮
```

### 5.13 Shader Editor — 着色器编辑器

```
engine/editor/shader_editor/
├── shader_graph.h           // 着色器节点图
├── shader_node.h            // 节点类型
├── shader_codegen.h         // 节点图 → GLSL/HLSL 代码生成
├── shader_preview.h         // 实时预览球/材质预览
└── nodes/
    ├── input_nodes.h        // UV, VertexColor, Time, etc.
    ├── texture_nodes.h      // SampleTexture, Cubemap, etc.
    ├── math_nodes.h         // Add, Multiply, Lerp, etc.
    ├── utility_nodes.h      // Fresnel, ViewDir, WorldNormal
    └── output_nodes.h       // PBR Output, Unlit Output
```

### 5.14 Sequencer — 时间轴动画

```
engine/sequencer/
├── sequence.h               // 序列资产
├── track.h                  // 轨道基类
├── tracks/
│   ├── transform_track.h    // 位移/旋转/缩放关键帧
│   ├── property_track.h     // 任意属性动画（反射驱动）
│   ├── camera_cut_track.h   // 镜头切换
│   ├── animation_track.h    // 骨骼动画触发
│   ├── event_track.h        // 事件触发（Lua 回调）
│   ├── audio_track.h        // 音频播放
│   └── particle_track.h     // 粒子特效触发
├── sequencer_player.h       // 运行时播放器
└── curve.h                  // 贝塞尔曲线/关键帧插值
```

### 5.15 Asset Pipeline — 资产管线（引擎专属格式）

这是当前计划**最关键的缺失模块**。没有资产管线，引擎永远只能"加载原始文件"，无法做到快速加载、跨平台、依赖追踪、版本管理。

```
engine/resource/
├── asset_registry.h         // 全局资产注册表（UUID → 磁盘路径 → 运行时句柄）
├── asset_handle.h           // 类型安全的资产引用句柄（AssetHandle<Texture>）
├── asset_uuid.h             // 128-bit UUID 生成与序列化
├── asset_metadata.h         // .meta 文件（导入设置、UUID、依赖列表）
├── asset_database.h         // 资产数据库（编辑器模式：扫描 + 索引全部资产）
├── asset_importer.h         // 导入器基类
├── importers/
│   ├── texture_importer.h   // PNG/JPG/EXR → .nova_tex (GPU 压缩 + mip)
│   ├── model_importer.h     // FBX/GLTF/OBJ → .nova_mesh + .nova_skel + .nova_anim
│   ├── shader_importer.h    // GLSL/HLSL → .nova_shader (预编译 + 变体缓存)
│   ├── material_importer.h  // .nova_mat (材质模板 + 参数值)
│   └── audio_importer.h     // WAV/OGG → .nova_audio
├── asset_compiler.h         // 离线批量编译工具（CI / 打包用）
└── asset_packager.h         // 资产打包（发布时合并为 .pak 归档）
```

**引擎专属格式定义**：

| 源格式 | 引擎格式 | 内容 |
|--------|----------|------|
| PNG/JPG/EXR/HDR | `.nova_tex` | GPU 压缩纹理 (BC/ASTC) + mipchain + 元信息 |
| FBX/GLTF/OBJ | `.nova_mesh` | 优化顶点布局 + 索引 + 子网格 + 包围盒 |
| FBX/GLTF (骨骼) | `.nova_skel` | 骨骼层次 + bind pose |
| FBX/GLTF (动画) | `.nova_anim` | 压缩关键帧数据 |
| GLSL/HLSL | `.nova_shader` | SPIR-V + 反射数据 + 变体哈希 |
| JSON 定义 | `.nova_mat` | 材质模板引用 + 参数覆盖 + 纹理引用(UUID) |
| JSON 定义 | `.nova` | 场景文件（实体列表，全部用 UUID 引用资产） |
| JSON 定义 | `.nova_prefab` | 预制体（可嵌套实例化） |
| WAV/OGG | `.nova_audio` | 压缩音频 + 元信息 |

**UUID 引用系统**：

```
每个资产文件旁生成 .meta 文件：

assets/models/Tree/tree.obj          ← 原始源文件
assets/models/Tree/tree.obj.meta     ← 元信息

.meta 内容：
{
  "uuid": "a3f8c1e0-7b2d-4f1a-9c3e-5d6a7b8c9d0e",
  "importer": "ModelImporter",
  "import_settings": {
    "scale": 1.0,
    "generate_normals": true,
    "optimize_mesh": true
  },
  "dependencies": [],
  "last_modified": "2026-03-09T10:00:00Z"
}
```

- 场景/预制体/材质内部**只引用 UUID**，不引用路径
- 移动/重命名文件时，UUID 不变，引用不断裂
- 编辑器通过 AssetDatabase 维护 UUID ↔ 路径映射
- 运行时通过 AssetRegistry 做 UUID → 句柄查找

**资产句柄（Handle）系统**：

```cpp
// 类型安全、引用计数、支持异步加载
AssetHandle<Texture> albedo = assetManager.load<Texture>(uuid);
if (albedo.isReady()) {
    rhi->bindTexture(albedo.get());
}
// Handle 析构时自动 unref，引用归零时可卸载
```

**开发/发布双模式**：

```
[编辑器模式]  直接从源目录 import → cache 中间格式 → 运行时加载
              修改 .meta 重新导入，支持热加载

[发布模式]    asset_compiler 离线全量编译 → .pak 打包
              运行时只读 .pak，无 import 开销，启动极快
```

---

### 5.16 Culling & LOD — 裁剪与细节层次

```
engine/renderer/culling/
├── frustum_culling.h        // 视锥裁剪（AABB / OBB / Sphere）
├── occlusion_culling.h      // 遮挡裁剪（Hi-Z / Software Rasterizer）
├── lod_system.h             // 网格 LOD 选择（距离/屏幕占比）
├── draw_call_sorter.h       // 绘制排序（材质/深度/透明优先级）
└── batch_collector.h        // 合批收集（相同材质 + 相同网格 → Instancing）
```

当场景物体数量超过几百个，没有裁剪和合批，帧率会直线下跌。这不是优化，是**基础设施**。

---

### 5.17 Lighting Architecture — 光照架构

```
engine/renderer/lighting/
├── light_manager.h          // 光源收集、排序、分配
├── clustered_forward.h      // 3D Cluster 光源分配（支持数百点光/聚光）
├── shadow_atlas.h           // 动态阴影图集（多光源共享一张大 Atlas）
├── light_probe.h            // 光照探针（SH / Irradiance Volume）
├── reflection_probe.h       // 反射探针（Cubemap 烘焙/实时）
└── exposure_controller.h    // 自动曝光（直方图 / 平均亮度）
```

当前只有 1 个方向光 + 1 个点光，硬编码在 Scenario 里。正式引擎需要：
- 动态多光源（Clustered Forward/Deferred）
- Shadow Atlas 管理（不是每个光源一张独立 shadowmap）
- 探针系统为间接光照提供数据

---

### 5.18 Input Action System — 输入动作映射

```
engine/platform/
├── input_action.h           // 动作定义（"Jump", "Fire", "MoveForward"）
├── input_mapping.h          // 动作 → 物理按键/轴映射表
└── input_context.h          // 输入上下文栈（游戏/UI/载具/飞行 各自一套映射）
```

游戏代码不应该写 `if (isKeyPressed(KEY_SPACE))`，而应该写 `if (input.isActionTriggered("Jump"))`。
这样键位重映射、手柄适配、编辑器/游戏输入切换都走统一路径。

---

### 5.19 Editor — 编辑器增强

在现有 11 个面板基础上，新增/增强：

| 面板/功能 | 状态 | 内容 |
|-----------|------|------|
| **Terrain Editor Panel** | 新增 | 画笔工具栏 + 地形参数 + 图层管理 |
| **Ocean Settings Panel** | 新增 | 海洋参数实时调节 |
| **Shader Graph Panel** | 增强 | 从蓝图 UI 扩展为独立着色器编辑器 |
| **Animation Panel** | 新增 | 动画状态机可视化 + 混合树 |
| **Physics Debug Panel** | 新增 | Jolt 可视化 + 碰撞体编辑 |
| **Blueprint Panel** | 增强 | 接入 Blueprint VM 后端 |
| **Sequencer Panel** | 增强 | 绑定运行时对象，支持所有轨道类型 |
| **Lua Console** | 新增 | 交互式 Lua REPL |
| **NavMesh Visualizer** | 新增 | 导航网格显示 + 烘焙 |
| **Play Mode** | 新增 | 编辑器内游戏预览（Play/Pause/Stop） |
| **Asset Import Dialog** | 新增 | 拖入文件 → 选择导入设置 → 生成 .meta + 引擎格式 |
| **Asset Thumbnail Cache** | 新增 | AssetBrowser 缩略图预览（异步生成 + 磁盘缓存） |
| **Multi-Viewport** | 后期 | 正交视图（Top/Front/Side）+ 多 3D 视口 |
| **Graphics Settings Panel** | 新增 | 质量预设、分辨率、后处理开关 |

---

## 6. 目标目录结构

```
NovaEngine/
├── CMakeLists.txt
├── README.md
├── ENGINE_ROADMAP.md
│
├── engine/                      # 引擎核心库（编译为静态库/动态库）
│   ├── CMakeLists.txt
│   ├── core/
│   │   ├── types.h
│   │   ├── assert.h
│   │   ├── logger.h / .cpp
│   │   ├── memory/
│   │   ├── containers/
│   │   ├── math/
│   │   ├── events/
│   │   ├── jobs/
│   │   ├── profiler/
│   │   └── reflection/
│   │
│   ├── platform/
│   │   ├── window.h / .cpp          # SDL3
│   │   ├── input.h / .cpp
│   │   ├── file_system.h / .cpp
│   │   ├── file_watcher.h / .cpp
│   │   └── timer.h / .cpp
│   │
│   ├── rhi/
│   │   ├── rhi.h
│   │   ├── rhi_types.h
│   │   ├── rhi_device.h
│   │   ├── opengl/ ...
│   │   ├── vulkan/ ...
│   │   └── d3d12/ ...
│   │
│   ├── resource/
│   │   ├── asset_manager.h / .cpp
│   │   ├── shader_compiler.h / .cpp
│   │   ├── texture_importer.h / .cpp
│   │   ├── model_importer.h / .cpp
│   │   └── hot_reload_manager.h / .cpp
│   │
│   ├── renderer/
│   │   ├── render_graph/
│   │   ├── material/
│   │   ├── passes/
│   │   ├── environment/
│   │   ├── terrain/
│   │   ├── ocean/
│   │   └── particles/
│   │
│   ├── ecs/
│   │   ├── world.h / .cpp
│   │   ├── entity.h
│   │   ├── components/ ...
│   │   ├── systems/ ...
│   │   └── prefab.h / .cpp
│   │
│   ├── scene/
│   │   ├── scene.h / .cpp
│   │   ├── scene_serializer.h / .cpp
│   │   └── scene_manager.h / .cpp
│   │
│   ├── physics/
│   │   ├── physics_world.h / .cpp
│   │   ├── character_controller.h / .cpp
│   │   └── raycast.h / .cpp
│   │
│   ├── animation/
│   │   ├── skeleton.h / .cpp
│   │   ├── animation_clip.h / .cpp
│   │   └── animation_state_machine.h / .cpp
│   │
│   ├── audio/
│   │   └── audio_system.h / .cpp    # miniaudio
│   │
│   ├── ai/
│   │   ├── behavior_tree/
│   │   ├── state_machine/
│   │   ├── blackboard.h
│   │   └── navigation/
│   │
│   └── scripting/
│       ├── lua/
│       ├── blueprint/
│       └── hot_reload/
│
├── editor/                      # 编辑器应用（依赖 engine 库）
│   ├── CMakeLists.txt
│   ├── main.cpp                 # 编辑器入口
│   ├── editor_application.h / .cpp
│   ├── editor_context.h / .cpp
│   ├── panels/ ...
│   ├── shader_editor/ ...
│   ├── terrain_editor/ ...
│   └── gizmos/ ...
│
├── runtime/                     # 独立运行时（无编辑器 UI，发布用）
│   ├── CMakeLists.txt
│   └── main.cpp
│
├── assets/                      # 默认资产
│   ├── shaders/
│   ├── textures/
│   ├── models/
│   ├── materials/
│   ├── scenes/
│   ├── scripts/                 # Lua 脚本
│   └── blueprints/              # 蓝图资产
│
├── third_party/                 # 第三方依赖
│   ├── CMakeLists.txt
│   ├── SDL3/
│   ├── entt/
│   ├── jolt/
│   ├── sol2/
│   ├── lua/
│   ├── imgui/
│   ├── imguizmo/
│   ├── nlohmann_json/
│   ├── spdlog/
│   ├── assimp/
│   ├── glm/
│   ├── stb/
│   ├── miniaudio/
│   ├── efsw/
│   ├── fastnoise2/
│   ├── glslang/                 # Shader 编译器
│   └── recastnavigation/
│
├── tools/                       # 构建工具/资产管道
│   ├── asset_compiler/          # 离线资产处理
│   └── shader_preprocessor/     # Shader 预处理/变体生成
│
└── docs/
    ├── architecture.md
    ├── coding_style.md
    └── module_guides/
```

---

## 7. 开发路线（分阶段）

### Phase 0 — 基础设施加固（2-3 周）

> **目标**：在不破坏当前功能的前提下，建立可靠的工程基础

| # | 任务 | 详情 |
|---|------|------|
| 0.1 | 包管理引入 | CMake + vcpkg/CPM，替代手动 lib 管理 |
| 0.2 | 引入 spdlog | 替换现有 Logger，统一日志格式 |
| 0.3 | 引入 nlohmann/json | 为序列化做准备 |
| 0.4 | 引入 EnTT | 头文件引入，不立即启用 |
| 0.5 | 基础类型与断言 | `types.h`, `assert.h` |
| 0.6 | 事件系统 | 类型安全的 EventBus，替代硬编码回调 |
| 0.7 | 目录结构重组 | 按目标结构重新布局 src/include |
| 0.8 | 编辑器/运行时 分离 CMake 目标 | `engine` (lib) + `editor` (exe) + `runtime` (exe) |
| 0.9 | UUID 基础设施 | `asset_uuid.h`：128-bit UUID 生成，为后续资产管线打地基 |
| 0.10 | 固定时间步框架 | 主循环实现 fixed timestep（物理/脚本） + variable timestep（渲染） |
| 0.11 | 配置系统骨架 | 引擎参数序列化/反序列化（JSON），支持命令行覆盖 |

**验收**：项目成功编译运行，视觉效果与当前一致，构建系统干净。

---

### Phase 1 — RHI 抽象 + SDL3 迁移（4-6 周）

> **目标**：建立渲染后端抽象层，用 SDL3 替换 GLFW

| # | 任务 | 详情 |
|---|------|------|
| 1.1 | 定义 RHI 接口 | Buffer, Texture, Shader, Pipeline, Framebuffer, CommandList |
| 1.2 | OpenGL 4.6 后端 | 用 DSA (Direct State Access) 风格重写现有 GL 调用 |
| 1.3 | 迁移 Shader 类 | `Shader` → `RHIShader` + `RHIPipeline` |
| 1.4 | 迁移 Mesh/Model | VAO/VBO → `RHIBuffer` |
| 1.5 | 迁移 Framebuffer | 现有 FBO → `RHIFramebuffer` + `RHITexture` |
| 1.6 | 迁移 RenderPass | 每个 IRenderPass 实现改用 RHI 接口 |
| 1.7 | SDL3 窗口 | 替换 GLFW 窗口创建/事件循环 |
| 1.8 | SDL3 输入 | 统一输入系统，支持手柄 |
| 1.9 | ImGui SDL3 后端 | `imgui_impl_sdl3` + `imgui_impl_opengl3` |
| 1.10 | Input Action 映射 | 动作定义 + 键位映射表 + 上下文栈，替代直接键码判断 |

**验收**：所有现有 Scenario 通过 RHI + SDL3 正常运行，保持功能一致。

---

### Phase 2 — ECS + 场景序列化（4-5 周）

> **目标**：引入 ECS 架构，实现场景存储/加载

| # | 任务 | 详情 |
|---|------|------|
| 2.1 | World 封装 | EnTT registry 封装，Entity handle |
| 2.2 | 基础组件 | Transform, MeshRenderer, Camera, Light |
| 2.3 | Transform 系统 | 父子层级传播 |
| 2.4 | Render 系统 | 从 ECS 提取可渲染实体 → 渲染队列 |
| 2.5 | 场景序列化 | JSON 格式场景保存/加载 |
| 2.6 | 预制体系统 | Prefab 序列化 + 实例化 |
| 2.7 | Scenario → ECS 桥接 | 现有 4 个 Scenario 转为 ECS 场景模板 |
| 2.8 | 编辑器 ECS 适配 | SceneHierarchy / Inspector 读写 ECS |
| 2.9 | 反射系统 (轻量) | 属性注册宏，驱动 Inspector + 序列化 |
| 2.10 | Undo/Redo 扩展 | 任意组件属性变更记录 |
| 2.11 | 资产管线 v1 | .meta 文件生成 + UUID 注册表 + AssetHandle 句柄系统 |
| 2.12 | 资产导入器 | Texture/Model/Shader 源文件 → 引擎中间格式 (.nova_tex/.nova_mesh) |
| 2.13 | 视锥裁剪 | AABB 视锥裁剪基础实现，Render System 提交前先过滤 |

**验收**：可在编辑器中创建实体、添加组件、保存/加载场景文件。资产通过 UUID 引用，重命名不断裂。

---

### Phase 3 — Render Graph + 材质系统（4-5 周）

> **目标**：将渲染管线从硬编码升级为数据驱动的渲染图

| # | 任务 | 详情 |
|---|------|------|
| 3.1 | Render Graph 核心 | 图构建、编译（拓扑排序 + 资源分配）、执行 |
| 3.2 | 虚拟资源管理 | 自动纹理/Buffer 生命周期 |
| 3.3 | 迁移现有 Pass | GBuffer, Shadow, SSAO, HDR, Bloom → RenderGraph 节点 |
| 3.4 | Material Template | PBR Standard/Unlit 材质模板 |
| 3.5 | Shader 变体系统 | 宏排列 + 缓存编译 |
| 3.6 | Shader 热加载 | 文件变更自动重编译 |
| 3.7 | 材质 Inspector | 材质参数编辑面板 |
| 3.8 | Render Debug 增强 | RenderGraph 可视化（显示 pass 拓扑 + 资源流） |
| 3.9 | Clustered Lighting | 3D Cluster 光源分配，支持数十/数百个点光源/聚光灯 |
| 3.10 | Shadow Atlas | 多光源共享阴影图集，动态分辨率分配 |
| 3.11 | Draw Call 排序 + 合批 | 材质排序 → Instancing 合批 → 减少 draw call |
| 3.12 | 后处理体积 | PostProcessVolume 组件（空间区域触发 PP 参数覆盖） |

**验收**：渲染结果一致，Render Graph 可在编辑器中可视化查看，材质可编辑，多光源场景流畅。

---

### Phase 4 — 物理引擎 + Lua 脚本（5-6 周）

> **目标**：游戏交互的两大基石

| # | 任务 | 详情 |
|---|------|------|
| 4.1 | Jolt Physics 集成 | 初始化、世界管理、形状创建 |
| 4.2 | Rigidbody 组件 | Static / Dynamic / Kinematic |
| 4.3 | Collider 组件 | Box, Sphere, Capsule, Mesh, Heightfield |
| 4.4 | Physics System | ECS 同步（Transform ↔ Body） |
| 4.5 | Raycast API | 射线/形状投射查询 |
| 4.6 | Character Controller | 基础角色运动 |
| 4.7 | Physics Debug Draw | 碰撞体线框可视化 |
| 4.8 | Lua VM 集成 | sol2 封装，脚本资产加载 |
| 4.9 | Lua API 绑定 | Entity / Transform / Input / Physics / Math |
| 4.10 | Script 组件 | on_begin_play / on_update / on_destroy |
| 4.11 | Lua 热加载 | 脚本文件变更自动重加载 |
| 4.12 | Lua Console 面板 | 交互式 Lua REPL |
| 4.13 | Play Mode | 编辑器内 Play / Pause / Stop（状态快照/恢复）|

**验收**：可在编辑器中放置有碰撞的物体，用 Lua 脚本控制行为，点击 Play 即时预览。

---

### Phase 5 — 地形系统（4-5 周）

> **目标**：可编辑的程序化地形生成与渲染

| # | 任务 | 详情 |
|---|------|------|
| 5.1 | Heightmap 生成 | FastNoise2 多层叠加 |
| 5.2 | 侵蚀模拟 | 水力侵蚀算法 (GPU compute) |
| 5.3 | 地形 LOD 渲染 | Clipmap / CDLOD |
| 5.4 | Splatmap 纹理混合 | 4-8 层地表纹理，按高度/坡度/噪声混合 |
| 5.5 | Terrain Brush | 编辑器画笔（升降/平滑/平坦/纹理） |
| 5.6 | Terrain Panel | 工具栏 + 图层管理 + 生成参数 |
| 5.7 | 植被散布 | GPU Instancing 草/树，密度图控制 |
| 5.8 | 地形碰撞 | Heightfield Collider → Jolt |
| 5.9 | 地形序列化 | 高度图 + Splatmap 保存/加载 |

**验收**：可在编辑器中程序化生成地形、用画笔雕刻、刷纹理、散布植被，物理碰撞正常。

---

### Phase 6 — 海洋 + 骨骼动画 + 音频（5-6 周）

> **目标**：丰富环境与角色表现

| # | 任务 | 详情 |
|---|------|------|
| 6.1 | 海洋 FFT 波浪 | Phillips 频谱 + GPU FFT（Compute Shader） |
| 6.2 | 海洋渲染 | 投影网格 + PBR 水面（SSR/Fresnel/散射） |
| 6.3 | 泡沫 + 海岸线 | Foam mask + shoreline 混合 |
| 6.4 | 水下效果 | 后处理：色调偏移 + 焦散 |
| 6.5 | Ocean Panel | 海洋参数实时调节 |
| 6.6 | 骨骼动画加载 | Assimp → Skeleton + AnimationClip |
| 6.7 | GPU 蒙皮 | 顶点着色器骨骼矩阵变换 |
| 6.8 | 动画回放 | AnimationPlayer 插值更新 |
| 6.9 | 动画状态机 | 状态切换 + 过渡混合 |
| 6.10 | 音频系统 | miniaudio 封装，AudioSource 组件 |
| 6.11 | 空间音频 | 3D 衰减 + 遮挡（简易） |

**验收**：海洋 + 地形共存渲染正常，角色可播放骨骼动画，有背景音效。

---

### Phase 7 — AI 系统 + 蓝图 VM（4-5 周）

> **目标**：游戏逻辑的高级工具

| # | 任务 | 详情 |
|---|------|------|
| 7.1 | FSM 运行时 | 状态 + 转换 + Blackboard |
| 7.2 | 行为树运行时 | Composite + Decorator + Action 节点 |
| 7.3 | 行为树编辑器 | 可视化编辑 + 实时调试高亮 |
| 7.4 | NavMesh 集成 | Recast/Detour 导航网格烘焙 |
| 7.5 | 寻路系统 | A* 查询 + 路径平滑 |
| 7.6 | NavMesh 可视化 | 编辑器中显示导航网格 |
| 7.7 | Blueprint VM | 节点图编译 → 字节码 → 解释执行 |
| 7.8 | 蓝图节点库 | Math / Flow / Entity / Physics / Event 节点 |
| 7.9 | 蓝图调试 | 实时连线高亮 + 断点 + 值预览 |
| 7.10 | 蓝图 ↔ Lua 互操作 | 蓝图可调用 Lua 函数，反之亦然 |

**验收**：AI 角色可用行为树巡逻/追击，蓝图可驱动简单游戏逻辑。

---

### Phase 8 — Shader 编辑器 + Sequencer 绑定（3-4 周）

> **目标**：材质与过场动画的可视化编辑

| # | 任务 | 详情 |
|---|------|------|
| 8.1 | Shader Graph 节点定义 | Input / Math / Texture / Output 节点 |
| 8.2 | Shader 代码生成 | 节点图 → GLSL 片段着色器 |
| 8.3 | Shader 实时预览 | 材质球/模型预览窗口 |
| 8.4 | Shader Graph 序列化 | JSON 保存/加载 |
| 8.5 | Sequencer 运行时绑定 | Track → ECS Entity 属性映射 |
| 8.6 | Camera Cut Track | 镜头切换 + 过渡 |
| 8.7 | Event Track | Lua/蓝图回调触发 |
| 8.8 | Sequencer 播放器 | 运行时播放 + 编辑器预览 |
| 8.9 | 曲线编辑器 | 贝塞尔关键帧编辑 |

**验收**：可用节点拖拽创建材质，Sequencer 可编排过场镜头。

---

### Phase 9 — Vulkan 后端（6-8 周）

> **目标**：第二渲染后端，验证 RHI 抽象的正确性

| # | 任务 | 详情 |
|---|------|------|
| 9.1 | Vulkan 初始化 | Instance, Device, Queue, Swapchain |
| 9.2 | VulkanBuffer | 顶点/索引/Uniform 缓冲 |
| 9.3 | VulkanTexture | 纹理创建/采样器/布局转换 |
| 9.4 | VulkanShader | SPIR-V 模块加载 |
| 9.5 | VulkanPipeline | Graphics / Compute PSO |
| 9.6 | VulkanFramebuffer | Render Pass + Framebuffer |
| 9.7 | VulkanCommandList | 命令录制/提交/同步 |
| 9.8 | VulkanDescriptor | 描述符集布局/池/分配 |
| 9.9 | Shader 交叉编译 | GLSL → SPIR-V (glslang) |
| 9.10 | 全 Pass 验证 | 所有渲染 pass 在 Vulkan 下正常 |
| 9.11 | 性能对比 | OpenGL vs Vulkan 基准测试 |

**验收**：启动参数 `--rhi=vulkan` 时，完整场景正确渲染。

---

### Phase 10 — 打磨与发布准备（持续）

| # | 任务 | 详情 |
|---|------|------|
| 10.1 | 粒子系统 | GPU 粒子 + 事件触发 |
| 10.2 | 后处理栈增强 | TAA, DOF, Motion Blur, Volumetric Fog |
| 10.3 | PBR + IBL | Image-Based Lighting 完整管线 |
| 10.4 | 全局光照 | Cascaded Voxel Cone Tracing 或 Screen-Space GI |
| 10.5 | 动画混合树 | 1D/2D Blend Space |
| 10.6 | D3D12 后端 | 第三后端 |
| 10.7 | Asset Pipeline v2 | 离线批量编译 + .pak 打包 + 发布模式零导入启动 |
| 10.8 | 场景流式加载 | World Partition / Streaming |
| 10.9 | 文档与示例 | API 文档 + 教程场景 |
| 10.10 | 性能优化 | GPU-Driven Rendering, Indirect Draw, Culling |

---

## 8. 里程碑与验收标准

| 里程碑 | 对应 Phase | 关键交付 | 验收标准 |
|--------|-----------|---------|----------|
| **M0: 工程基线** | Phase 0 | 包管理 + 目录重组 + 事件系统 | `cmake --build` 成功，所有场景运行正常 |
| **M1: RHI 可用** | Phase 1 | RHI OpenGL 后端 + SDL3 | 通过 RHI 渲染与之前视觉一致 |
| **M2: 编辑器可用** | Phase 2 | ECS + 序列化 + 资产管线 v1 + 编辑器 | 可创建/编辑/保存/加载场景，资产 UUID 引用不断裂 |
| **M3: 渲染升级** | Phase 3 | Render Graph + 材质 + 光照架构 | Render Graph 驱动全部渲染，多光源 Clustered 可用 |
| **M4: 可交互** | Phase 4 | 物理 + Lua + Play Mode | 物理世界运行，Lua 脚本控制实体 |
| **M5: 大世界** | Phase 5 | 地形系统 | 可编辑地形，物理碰撞，植被 |
| **M6: 完整表现** | Phase 6 | 海洋 + 动画 + 音频 | 海洋渲染，角色动画，音效 |
| **M7: 智能化** | Phase 7 | AI + 蓝图 | 行为树 AI + 蓝图驱动逻辑 |
| **M8: 创作工具** | Phase 8 | Shader Editor + Sequencer | 可视化创建材质和过场 |
| **M9: 多后端** | Phase 9 | Vulkan 后端 | Vulkan 完整运行全部场景 |

---

## 9. 风险与缓解策略

| 风险 | 影响 | 概率 | 缓解 |
|------|------|------|------|
| RHI 抽象泄漏 | OpenGL 特定行为渗透到引擎层 | 高 | 严格接口隔离 + 每次加后端验证 |
| ECS 迁移断裂 | 现有场景功能在迁移中丢失 | 中 | 渐进迁移 + 保留 Scenario 作为回退 |
| 第三方库冲突 | ABI 或版本不兼容 | 中 | vcpkg 统一管理 + CI 验证 |
| Shader 跨后端 | GLSL → SPIR-V 语义差异 | 高 | 标准化 Shader 方言 + glslang 统一编译 |
| 编辑器复杂度爆炸 | ImGui 面板太多导致性能/维护问题 | 中 | 面板懒渲染 + 脏标记优化 |
| 地形内存消耗 | 大尺寸地形超出内存 | 低 | Clipmap LOD + 流式加载 + Virtual Texture |
| Jolt 版本更新 | API 不稳定 | 低 | 锁定版本 + 抽象物理接口 |
| 资产格式迁移 | 引擎格式变更导致历史资产不可读 | 中 | 格式头部带版本号 + 向前兼容读取器 |
| 资产 UUID 冲突 | 合并分支时不同机器生成相同 UUID | 低 | 使用 UUIDv4 (随机)，概率极小 |
| 裁剪粒度不当 | 过粗则无效，过细则 CPU 开销大 | 中 | 提供空间分区（BVH/Grid）+ 可调粒度 |
| 固定时间步漂移 | 物理帧与渲染帧不同步导致抖动 | 中 | 插值平滑（render 用插值后的 transform） |

---

## 10. 约束与原则

### 10.1 编码规范

- C++17（后期视需要升级到 C++20 modules）
- 命名空间：`nova::core`, `nova::rhi`, `nova::renderer`, `nova::ecs`, ...
- 头文件后缀 `.h`，实现文件 `.cpp`
- 类名 PascalCase，函数/变量 camelCase，常量 UPPER_SNAKE
- 每个模块独立编译单元，不允许跨模块直接 include 私有头

### 10.2 架构规则

```
上层可以依赖下层        ✅
下层不可以依赖上层      ✅ （通过事件/接口反转）
同层模块尽量不直接依赖  ✅ （通过事件解耦）
渲染代码禁止直接调用 GL/VK/DX  ✅ （必须走 RHI）
编辑器禁止直接读写 ECS 组件    ✅ （通过 Command 和 Query 接口）
```

### 10.3 构建规则

- 所有第三方库通过 vcpkg 或 CMake FetchContent 管理
- Debug / Release / RelWithDebInfo 三种配置
- Editor 构建和 Runtime 构建分离
- CI 自动构建 + 自动化 Shader 编译检查

---

## 11. Phase 0 落地任务单

> **定位**：本节只回答“Phase 0 现在具体做什么”。
> **原则**：只打地基，不追新功能，不把 Phase 1 的 SDL3/RHI 正式迁移提前透支到本阶段。

### 11.1 Phase 0 目标

- 把当前仓库从“可运行原型”整理成“可长期演进工程”。
- 不改动现有渲染效果和主要玩法表现，只改工程结构和公共基础设施。
- 给后续 SDL3、RHI、ECS、资产管线、序列化提供稳定落点。

### 11.2 完成标准

- 现有入口仍然可以启动、渲染、退出。
- 工程已经具备 `engine`、`editor`、`runtime` 三层拆分能力。
- 公共基础设施有统一入口：日志、路径、配置、UUID、事件、时间步。
- 第三方依赖管理不再靠手工拷贝库文件维持。

### 11.3 任务拆分

| 编号 | 任务 | 产出 | 验收口径 |
|------|------|------|----------|
| P0-01 | 重组顶层目录 | `engine/`, `editor/`, `runtime/`, `third_party/`, `tools/` 骨架 | 目录职责清晰，旧路径有迁移目标 |
| P0-02 | 拆分 CMake 目标 | `engine` 库、`editor` 可执行、`runtime` 可执行 | 工程可编译，目标边界清楚 |
| P0-03 | 接入依赖管理 | vcpkg 或 CPM.cmake 二选一并落地 | 第三方依赖不再手工复制 |
| P0-04 | 统一日志层 | `spdlog` 封装成引擎日志入口 | 新旧模块都能通过统一接口输出日志 |
| P0-05 | 建立配置系统 | `engine_config.json` 或等价配置文件 | 启动时可读取，命令行可覆盖关键项 |
| P0-06 | 建立 UUID 基础设施 | `asset_uuid.h` + UUID 生成/序列化工具 | UUID 可生成、保存、比较、打印 |
| P0-07 | 建立事件总线 | `event_bus.h` + 基础事件类型 | 窗口/输入/应用生命周期可经事件分发 |
| P0-08 | 建立时间步框架 | fixed timestep + variable timestep 主循环骨架 | 物理和渲染时间推进已解耦 |
| P0-09 | 收口路径系统 | 项目根、资产根、缓存根、配置根统一获取 | 不再依赖脆弱工作目录 |
| P0-10 | 统一命名空间与模块边界 | `nova::core`, `nova::platform`, `nova::renderer` 等 | 新代码不再继续扩散旧命名 |
| P0-11 | 明确旧 demo 地位 | 旧入口只保留参考属性，不再阻碍主线 | 正式入口和历史入口职责分离 |
| P0-12 | 建立最小 CI | 至少 Debug 构建 + 路径/Shader 基线检查 | 提交后能快速发现结构性破坏 |

### 11.4 推荐执行顺序

1. 先做目录和 CMake 拆分，避免后续公共设施落到错误位置。
2. 再做日志、路径、配置，让工程先具备“可管理性”。
3. 然后接 UUID、事件、时间步，这些是后续资产管线和运行时演进的共用基础。
4. 最后处理旧 demo 定位和最小 CI，给主线收尾。

### 11.5 本阶段明确不做

- 不正式切 SDL3 实现；Phase 0 只为 SDL3 迁移腾结构位置。
- 不引入 ECS 运行时，不改场景组织方式。
- 不实现资产导入器，只把 UUID 和路径系统打稳。
- 不新增渲染效果，不碰 Vulkan/D3D12。

### 11.6 Phase 0 结束后的直接下一步

- 进入 Phase 1，开始 GLFW → SDL3 和 OpenGL → RHI 抽象迁移。
- 迁移期间优先保持视觉一致，不把“基础设施升级”演变成“功能重写”。

> **下一步行动**：从 Phase 0 开始，先执行目录结构重组和包管理引入。
> 需要开始哪个 Phase，直接告知即可。
