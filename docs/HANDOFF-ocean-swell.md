# HANDOFF: 海洋大浪/涌浪（FFT-only 方案）交接文档

> 生成日期: 2026-08-04。本文件随代码一并提交入库，换机器 `git pull` 即可恢复全部上下文。
> 规划/设计文档: `.omo/drafts/ocean-swell-layer.md`（git-ignored，本机有）; 计划: `.omo/plans/ocean-swell-layer.md`（git-ignored，本机有）。

## 一、本次做了什么（已实现并验证）

在 `OceanFftPlanScenario`（四叉树 LOD + 1024²×4 级联 FFT 海洋）上，用**纯 FFT 频谱方案**（用户明确排除 Gerstner）实现了"大浪/涌浪"：

### 1. 真涌浪带（双谱设计）
- 每级联的次级频谱从"+40° 交叉波"（去条带用）改造成**真长程涌浪带**：windSpeed=5 m/s、fetch≈8880 km、γ=6、swell=0.8、方向 +40°。
- JONSWAP 峰 ω_p≈0.30 rad/s → 主波长 λ≈700 m，落入 C0（256-2048 m）长波带。
- 代码：`src/engine/scene/ocean_fft_plan_simulation.cpp` 的 `initialize()` 次级谱默认 + `setSwellParams()`（新增方法，含 λ→fetch 逆公式与输入清洗）。

### 2. 长波能量权重再平衡
- `kCascadeScaleWeight` {0.29, 0.86, 1.71, 2.29} → {1.1, 1.0, 1.4, 2.2}（C0 ×3.8）。
- 注意：Σw²≈9.0 只是初始启发值；权威校验是实测 `sigmaTotal` vs `lastHs/4 × globalAmplitude`（relErr < 25%）。

### 3. C0 距离淡出扩展到地平线
- `kDispFadeStart[0]=8192` / `kDispFadeEnd[0]=16384`（原 4000/6000），fade 公式 `aDisp=1-smoothstep(start,end,dist)` 在网格边界 8192 m 处 t=0 → C0 全权重，远处长波不再被切断。

### 4. Scenario UI 4 个滑块
- Swell Intensity (0-1, 默认 0.3) / Swell Direction (±90°, 默认 +40) / Swell Gamma (1-7, 默认 6) / Swell Wavelength (150-1500 m, 默认 700)。
- 全部走 `setSwellParams()`（内部 markSpectrumDirty 重建谱）。
- 代码：`src/engine/runtime/ocean_fft_plan_scenario.cpp`。

### 5. 风格化夸张（用户反馈"太真实不够盗贼之海"后的追加改动）
- `kLambdaBase[0]` 0.8 → **1.3**（C0 长波 choppy 立峰，"浪墙"核心）。
- `kFoamWeights[0]` 0.0 → **0.4**（长波峰也出白浪花）。
- **注意**：C0 频谱权重尝试 1.6/1.4 均被 sigma 门禁驳回（relErr 0.386/0.296 > 0.25），最终回退 1.1。详见下方"三、已知限制"。

### 6. 文档
- `docs/fft-ocean_plan.md` 新增 §8.4 涌浪带（Swell band）：双谱设计、参数↔控件映射、λ→fetch 逆公式、sigma 归一化说明、FFT 周期限制。

## 二、验收结果（全部 PASS，证据在本机 .omo/evidence/）

- 构建：72/72 零警告（Ninja Debug，需 vcvars64 环境：`cmd /c "call "D:\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" && cmake --build build"`）。
- phase8 五检查全 PASS；`lambdaBar_C0 = 555.3 m`（涌浪峰进 C0，>400 达标）。
- `sigmaTotal` relErr = 0.174 < 0.25（默认 sea_state=2）。
- 截图（信息性）：sea_state=2 默认态偏平静；风暴态（sea_state 8-10 + 低视角）才出浪墙感。

## 三、已知限制 / 下一步（回家继续搞的方向）

1. **C0 能量放大受 sigma 门禁硬约束**：`lastHs/4 × globalAmplitude` 作为目标，C0 权重 > ~1.29 必然 relErr 超标。若要做"更巨大的浪"，需要**有意的设计变更**：要么放宽门禁（改 `refreshSpectrumMaxAbs` 的 target 公式或阈值），要么接受波高校准语义变化。这是本次未做的决定，等你拍板。
2. **FFT 2048 m 周期平铺感仍在**：FFT-only 路线的固有代价。若不能接受，未来可加 Gerstner 长波层打破平铺（当初被排除，可重新评估）。
3. **泡沫管线未动**：目前白浪花靠 FFT Jacobian 泡沫 + 新加的 C0 foamWeight 0.4。若想要盗贼之海那种"又白又宽、拖尾长"的泡沫，需要动泡沫管线（Foam Strength/Band Width 滑块已可调，但管线参数如 foamAddRate/decay 未动）。
4. **提交状态**：本次提交后，工作树应只有 `?? .omo/`（git-ignored）。
5. **模型路由修复**（非本项目代码，但影响继续开发）：`~/.config/opencode/opencode.json` 已加顶层 `"model": "opencode-go/deepseek-v4-flash"` + 全部 agent 显式指定，subagent 不再落到国外模型。换机器如遇同样问题照此修改。

### Phase 2（ocean-dramatization，已完成）

上一版"下一步"里的方向，本次已实施 A/B/C/D 四项：

- **A. wave scale 语义修复**（治着色崩根因）：`wave_scale` 从"频谱振幅倍率"改为 **render-time 位移缩放**——`uDisplacementScale` uniform 在顶点/片元采样后乘，斜率跟随几何，泡沫不缩放；`uGlobalAmplitude` 冻结 1.0，滑块不再改写它（sigma 门禁 target `lastHs/4 × globalAmplitude` 依赖其 = 1.0）。
- **B. 能量重配**：`kCascadeScaleWeight` {1.1, 1.0, 1.4, 2.2} → **{1.29, 1.01, 0.65, 0.57}**（门禁按 m0 加权 `sigmaTotal = sqrt(Σ w_c²·m0_c)` 校验，非简单 Σw²；计划的 {1.8, 1.4, 0.9, 0.8} 实测 relErr +0.634 失败，最终权重 = 原值 × 0.718 m0 加权归一化，实测 relErr ≈ +0.006；lambdaBar 不变，绝对浪高降 ~28% 由 render-time wave scale 补偿）。
- **C. 谱形游戏化**：默认涌浪波长 700→300 m（fetch 8.88e6→2.47e6 m / ≈8880→≈2470 km，ω_p≈0.4533）；主谱 gamma 3.3→5、次级谱 gamma 6→7；主谱 swell ξ 0.2→0.4（陡度 ×2.3，浪墙感）。
- **D. 泡沫配合**：`kFoamWeights` C0 0.4→0.6、C1 0.15→0.3（白浪花衬托浪墙）。

**新 lambdaBar 断言**：`lambdaBar_C0 ∈ (256, 400)`（预期 ≈290-310），**显式取代** Phase 1 的 `>400` 断言——旧断言在新默认（300 m 涌浪峰入 C0）下必 FAIL。新失败矩阵：<256 → inBand 失败 → 涌浪峰被挤出 C0 → 波长回调 400 m 重跑。

### Phase 3（ocean-hydrodynamics，泡沫激活，进行中）

本阶段把泡沫载体移到正确的短波级联，并修正泡沫阈值方向（Metis 审查纠正——之前草案方向反了）：

- **泡沫载体 C3/C2**：泡沫物理前提 J=(1+λDxx)(1+λDzz)−λ²Dxz² 只在短波（k 大）上成立；C0/C1 长波 k 太小**永不压缩**。`kCascadeScaleWeight` {1.29, 1.01, 0.65, 0.57} → **{1.0, 0.9, 1.1, 1.4}**（m0 份额 {7.9, 80.1, 11.5, 0.6}%，C1 主导不可升；C3 权重 1.4 → σ_C3 ≈ 0.138 打开 seaGate → 默认海况即出碎闪泡沫）；`kLambdaBase` {1.3, 1.2, 1.7, 1.5} → **{1.3, 1.6, 2.0, 1.8}**（C3 为泡沫主载体）；`kFoamWeights` {0.6, 0.3, 0.9, 0.8} → **{0.4, 0.3, 1.0, 1.0}**（C3/C2 为物理可压缩载体；C0/C1 永不压缩）。
- **阈值方向（提高非降低）**：`jacobianThreshold` 0.55 → **0.8**（compression=(thr−J)/thr，阈值越高弱压缩越易出泡沫，0.8 在滑块 [0.5, 1.0] 内）；`foamCrestGate` 0.4 → **0.25**（加宽垂直泡沫带）。
- **泡沫数学证明验收**（替代截图门禁）：从运行日志 phase7 读 per-cascade max Dxx/Dzz/Dxz，计算 `J_min_C3 = (1−λ·Dxx)(1−λ·Dzz)−λ²·Dxz²`（λ_C3 = 1.8），断言 **J_min_C3 < 0.8** 即泡沫确实产生；同时记录 J_min_C2（部分压缩）与 J_min_C1/C0（≥0.9，无泡沫）。默认态泡沫截图仅信息性，不做门禁。

### Phase 3.5（ocean-crest-foam，大浪卷泡沫激活，目标态）

**目标**：风暴态下 C1 大浪卷（64-256 m）出现可见白沫，修掉"C1 泡沫 = 0.0000"根因（四重因素压死：长波不陡挤不出压缩、压缩三次方急剧缩小、曲率关卡关掉长浪、wave scale 对泡沫零贡献）。修复四管齐下，数值全部 Python 预验证 + Metis 审查：

- **C1/C2 choppy lambda 提陡**：`kLambdaBase` {1.3, 1.6, 2.0, 1.8} → **{1.3, 2.8, 3.0, 1.8}**。C1 J_min 0.696→0.482、comp 13%→40%；C2 0.414→0.158、comp 48%→80%。长波压缩达阈值，泡沫载体从 C3/C2 扩展到 C1 大浪卷。C0 1.3、C3 1.8 保持。
- **有效 λ clamp（MUST-FIX）**：全局 slider × 级联 lambda 处 `effLambda = min(global · cascade, 4.0)`（lambdaX/Z 同理），防用户拉满全局 2.0 时 C2 有效 λ = 6.0 折叠（λ·Dxx = 1.31，C2 折叠阈值 ≈ 4.35）；默认路径（全局 1.0）零变化。
- **泡沫激活**：`foamAddRate` 6 → **20**（积累速率线性提升）；`foamCurvStart` 0.02 → **0.005**（C1 curvNorm ≈ 0.03 过关卡，curvMask 0.043→0.17，4× 开启）；compression **三次方→平方**（唯一 shader 改动，泡沫带更宽；单独不生效，依赖 λ 提陡）。
- **C3 饱和补偿（MUST-FIX）**：`kFoamWeights` {0.4, 0.3, 1.0, 1.0} → **{0.4, 0.3, 1.0, 0.6}**：addRate 20 时 C3 T* = 6.25 饱和，降权防泡沫带过宽"海面全白"。
- **验收数学（保守 curvMask = 0.17）**：从 phase7 日志（ss2）读 C1 的 Dxx/Dzz/Dxz，算 `T*_C1 = 0.3125 · 20 · S · 0.17 · crest(1) · sea(1)`，断言 **T*_C1 > 0.2**（max-Dxx texel）；ss10 振幅比 ss2 大 1.294×，T*_C1 只会更高。**宽度标准**：泡沫沿 crest ≥ 2 个 C1 texel（≥ 4 m），防"crest-tip 细丝不可见"。风暴态泡沫截图仅信息性，留用户交互确认（与 Phase 3 相同先例）。
- **零改动**：权重（kCascadeScaleWeight）、光照/网格/LOD、Gerstner、频谱全不动，sigma 门禁 relErr < 25% 自动保持有效（频谱不变）。

## 四、运行/验证速查

- 运行：`build\bin\OpenGLEngine.exe`（默认场景即 "Ocean FFT (Plan)"）。
- 浪墙配方：Sea State 8-10 + Swell Wavelength 250-350 + Swell Intensity 0.8-1.0 + Swell Gamma 7 + Foam Strength 1.5-2.0 + 相机贴近海面低视角。
- 验收日志关键字：`phase8: ... all PASS`、`sigmaTotal=... relErr=...`、`lambdaBar=...`。
