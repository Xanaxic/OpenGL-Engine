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

## 四、运行/验证速查

- 运行：`build\bin\OpenGLEngine.exe`（默认场景即 "Ocean FFT (Plan)"）。
- 浪墙配方：Sea State 8-10 + Swell Wavelength 250-350 + Swell Intensity 0.8-1.0 + Swell Gamma 7 + Foam Strength 1.5-2.0 + 相机贴近海面低视角。
- 验收日志关键字：`phase8: ... all PASS`、`sigmaTotal=... relErr=...`、`lambdaBar=...`。
