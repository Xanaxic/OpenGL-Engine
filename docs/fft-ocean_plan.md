# FFT Ocean 实时海洋模拟实施技术书

> 2026-09-20：海面泡沫、材质和光照的当前实现见 [海面材质说明](ocean-surface-material.md)。其中的参数与验证说明取代本文对应的旧着色方案；FFT 频谱与网格合同保持不变。粒子系统已移除。

## 0. 实施目标

从零实现一套基于海洋频谱与 GPU 逆快速傅里叶变换的实时海洋系统。

最终必须具备：

* 四级频谱级联；
* 每级联独立覆盖一个波长范围；
* JONSWAP 海洋频谱；
* 风浪与涌浪双频谱叠加；
* 有限水深修正；
* 方向扩散；
* 高斯随机初始复振幅；
* Hermitian 共轭对称；
* GPU 二维逆 FFT；
* 垂直位移；
* 水平挤压位移；
* 波面斜率；
* 位移 Jacobian；
* 动态泡沫生成与衰减；
* 多级联位移和法线合成；
* 相机距离衰减；
* 自适应曲面细分；
* 水面微表面高光；
* Fresnel 环境反射；
* 波峰散射；
* 泡沫着色；
* 完整调试视图和验收测试。

本技术书不包括：

* OpenGL 上下文创建；
* 窗口系统；
* 输入系统；
* Shader 编译器封装；
* 相机基础代码；
* 数学库；
* 资源管理框架；
* 场景系统；
* 岸线、浅滩、船只尾流和交互波。

---

# 1. 固定技术条件

执行模型必须假定下列能力已经可用：

```text
OpenGL 4.6 Core
GLSL 460
Compute Shader
Shader Storage Buffer Object
2D Texture Array
Image Load/Store
Tessellation Shader
Floating-point textures
Direct State Access，或等价传统接口
```

最低硬件条件：

```text
GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS >= 512
GL_MAX_COMPUTE_SHARED_MEMORY_SIZE 足够容纳 1024 个 vec4
支持 RGBA32F / RGBA16F image
支持 layered image2DArray 写入
```

严格模式参数：

```text
FFT_SIZE       = 1024
LOG2_FFT_SIZE  = 10
CASCADE_COUNT  = 4
SPECTRA_COUNT  = 8
PACKED_SLICES  = 8
```

解释：

```text
4 个级联
每级联 1024 × 1024 个频域模式
总模式数 = 4 × 1024 × 1024
         = 4,194,304
```

这四百多万个模式是 GPU 纹理中的频率分量，不是四百多万个对象，也不能在 CPU 上逐波循环。

---

# 2. 系统模块划分

实现以下模块：

```text
OceanSpectrum
OceanGpuResources
OceanSimulation
OceanFFT
OceanSurface
OceanRenderer
OceanDebug
```

职责：

## 2.1 OceanSpectrum

负责：

* 频谱参数管理；
* JONSWAP 参数推导；
* 四个级联的波数范围；
* 每级联两组方向频谱；
* 检测参数变化；
* 触发初始频谱重建。

## 2.2 OceanGpuResources

负责：

* 创建频谱纹理；
* 创建位移纹理；
* 创建斜率纹理；
* 创建调试纹理；
* 创建参数 SSBO；
* 检查纹理格式和尺寸；
* 统一释放资源。

## 2.3 OceanSimulation

负责组织 GPU Pass：

```text
Initial Spectrum
Conjugate Packing
Spectrum Evolution
Horizontal IFFT
Vertical IFFT
Map Assembly
Mip Generation
```

## 2.4 OceanFFT

负责：

* 一维复数逆 FFT；
* 水平变换；
* 垂直变换；
* 位反转；
* 蝶形运算；
* 归一化约定；
* 复信号打包。

## 2.5 OceanSurface

负责：

* 海面基础网格；
* 相机跟随；
* 世界坐标到级联 UV；
* Tessellation；
* GPU 位移。

## 2.6 OceanRenderer

负责：

* 合成四级位移；
* 合成斜率；
* 法线重建；
* Fresnel；
* 环境反射；
* Beckmann 高光；
* 波峰散射；
* 泡沫着色。

## 2.7 OceanDebug

负责：

* 单级联显示；
* 单通道显示；
* 频谱幅值显示；
* 位移显示；
* Jacobian 显示；
* 泡沫显示；
* NaN 和 Inf 检测；
* 性能时间记录。

---

# 3. GPU 资源布局

## 3.1 初始频谱纹理

名称：

```text
initialSpectrum
```

规格：

```text
目标：GL_TEXTURE_2D_ARRAY
尺寸：1024 × 1024 × 4
推荐格式：GL_RGBA32F
过滤：GL_NEAREST
Wrap：GL_REPEAT
Mip：不需要
```

每个 texel：

```text
R = Re(H0(k))
G = Im(H0(k))
B = Re(conj(H0(-k)))
A = Im(conj(H0(-k)))
```

开发完成后可测试改成 `RGBA16F`。首版必须先使用 `RGBA32F`，避免频谱和 FFT 精度问题被半精度掩盖。

---

## 3.2 FFT 工作纹理

名称：

```text
fourierData
```

规格：

```text
目标：GL_TEXTURE_2D_ARRAY
尺寸：1024 × 1024 × 8
格式：GL_RGBA32F
过滤：GL_NEAREST
Wrap：GL_REPEAT
Mip：不需要
```

每个 `vec4` 同时存储两个复数：

```text
RG = complex A
BA = complex B
```

每级联占两个 array layer：

```text
layer = cascade × 2
layer = cascade × 2 + 1
```

详细通道定义见第 11 章。

---

## 3.3 位移与泡沫纹理

名称：

```text
displacementFoam
```

规格：

```text
目标：GL_TEXTURE_2D_ARRAY
尺寸：1024 × 1024 × 4
格式：GL_RGBA16F
过滤：GL_LINEAR_MIPMAP_LINEAR
Wrap：GL_REPEAT
Mip：完整 mip chain
```

通道：

```text
R = 水平 X 位移
G = 垂直 Y 位移
B = 水平 Z 位移
A = 累积泡沫
```

---

## 3.4 斜率纹理

名称：

```text
slopeData
```

规格：

```text
目标：GL_TEXTURE_2D_ARRAY
尺寸：1024 × 1024 × 4
格式：GL_RG16F
过滤：GL_LINEAR_MIPMAP_LINEAR
Wrap：GL_REPEAT
Mip：完整 mip chain
```

通道：

```text
R = ∂Y/∂X
G = ∂Y/∂Z
```

---

## 3.5 可选调试纹理

名称：

```text
oceanDebugData
```

规格：

```text
目标：GL_TEXTURE_2D_ARRAY
尺寸：1024 × 1024 × 4
格式：GL_RGBA16F
```

通道可存：

```text
R = Jacobian
G = folding amount
B = spectrum magnitude
A = NaN 标记
```

正式版本可以移除，首版建议保留。

---

## 3.6 Spectrum SSBO

共 8 个结构，每个级联 2 个。

GPU 结构：

```text
scale
windAngle
spreadBlend
swell
alpha
peakOmega
gamma
shortWaveFade
```

全部使用 `float`，单结构 32 字节。

数组关系：

```text
spectra[cascade × 2 + 0] = 主频谱
spectra[cascade × 2 + 1] = 次频谱
```

次频谱 `scale <= 0` 时视为关闭。

---

# 4. 四级联设计

使用以下初始物理覆盖长度：

```text
Cascade 0：2048 m
Cascade 1：512 m
Cascade 2：128 m
Cascade 3：32 m
```

每级联纹理仍然是 1024×1024，但对应的物理空间尺寸不同。

波长范围：

| 级联 |     主要波长范围 | 用途         |
| -- | ---------: | ---------- |
| 0  | 256–2048 m | 超大型涌浪和整体起伏 |
| 1  |   64–256 m | 大型风浪       |
| 2  |    16–64 m | 中型波浪       |
| 3  |   0.5–16 m | 小波和表面细节    |

波长与波数关系：

$$
k=\frac{2\pi}{\lambda}
$$

每级联使用：

$$
k_{\min}=\frac{2\pi}{\lambda_{\max}}
$$

$$
k_{\max}=\frac{2\pi}{\lambda_{\min}}
$$

不能让四级联无条件计算完整波数范围，否则同一波长会被重复叠加四次。

级联边界不要完全硬切。使用约 10% 的重叠区域和 raised-cosine 权重：

$$
w(x)=\frac{1}{2}-\frac{1}{2}\cos(\pi x)
$$

其中 (x) 是波数进入或退出重叠区后的归一化位置。

每个频率的最终级联权重必须确保：

$$
\sum_{c=0}^{3} w_c(k)\approx1
$$

---

# 5. 波数网格

对每个级联 (c)，物理尺寸为 (L_c)。

频域采样间隔：

$$
\Delta k_c=\frac{2\pi}{L_c}
$$

纹理坐标：

```text
x ∈ [0, N-1]
y ∈ [0, N-1]
```

先转换为以零频为中心的整数坐标：

$$
n_x=x-\frac{N}{2}
$$

$$
n_z=y-\frac{N}{2}
$$

波数向量：

$$
\mathbf{k}=
(k_x,k_z)
=

(n_x\Delta k_c,n_z\Delta k_c)
$$

波数长度：

$$
k=\sqrt{k_x^2+k_z^2}
$$

方向：

$$
\theta=\operatorname{atan2}(k_z,k_x)
$$

当：

```text
k < 1e-6
```

必须直接将该频率写成零，禁止进入除法和色散公式。

---

# 6. 随机数与高斯复数

初始频谱需要稳定、可重复的高斯随机复数。

必须使用无状态哈希，输入至少包含：

```text
pixel x
pixel y
cascade index
global seed
```

同一个 seed 和参数必须产生完全一致的频谱。

生成两个均匀随机数：

$$
u_1,u_2\in(0,1)
$$

Box–Muller：

$$
r=\sqrt{-2\ln u_1}
$$

$$
\phi=2\pi u_2
$$

$$
\xi_r=r\cos\phi
$$

$$
\xi_i=r\sin\phi
$$

构造单位方差复高斯：

$$
\xi=
\frac{\xi_r+i\xi_i}{\sqrt2}
$$

实现要求：

```text
u1 >= 1e-7
```

否则 `log(0)` 会产生 Inf。

不得每帧重新生成随机数。随机初始频谱只在参数变化时重建。

---

# 7. 色散关系

使用有限水深色散关系：

$$
\omega(k)=
\sqrt{
gk\tanh(kh)
}
$$

其中：

```text
g = 9.81
h = 水深
```

建议初始值：

```text
depth = 200 m
```

深水情况下 (kh) 很大，公式自然退化为：

$$
\omega(k)\approx\sqrt{gk}
$$

为了避免双曲函数溢出：

```text
tanh 参数 clamp 到 20
cosh 参数 clamp 到 20
```

频谱从角频率空间转换到波数空间时需要：

$$
\frac{d\omega}{dk}
$$

令：

$$
T=\tanh(kh)
$$

则：

$$
\frac{d\omega}{dk}
=

\frac{
g\left[
T+kh\left(1-T^2\right)
\right]
}{
2\omega
}
$$

因为：

$$
1-\tanh^2(x)=\operatorname{sech}^2(x)
$$

实现时要求：

```text
omega >= 1e-6
```

---

# 8. JONSWAP 频谱

每个频谱由以下输入决定：

```text
windSpeed
windDirection
fetch
scale
gamma
spreadBlend
swell
shortWaveFade
```

## 8.1 峰值角频率

使用：

$$
\omega_p=
22
\left(
\frac{
U F
}{
g^2
}
\right)^{-0.33}
$$

其中：

```text
U = windSpeed
F = fetch
```

## 8.2 Alpha

$$
\alpha=
0.076
\left(
\frac{
gF
}{
U^2
}
\right)^{-0.22}
$$

输入必须限制：

```text
windSpeed >= 0.01
fetch >= 0.01
```

---

## 8.3 峰值增强

定义：

$$
\sigma=
\begin{cases}
0.07,&\omega\leq\omega_p\\
0.09,&\omega>\omega_p
\end{cases}
$$

$$
r=
\exp
\left[
-\frac{
(\omega-\omega_p)^2
}{
2\sigma^2\omega_p^2
}
\right]
$$

JONSWAP：

$$
S(\omega)=
\alpha g^2
\omega^{-5}
\exp
\left[
-\frac54
\left(
\frac{\omega_p}{\omega}
\right)^4
\right]
\gamma^r
$$

然后乘以用户能量缩放：

$$
S'(\omega)=
\text{scale}\cdot S(\omega)
$$

要求：

```text
omega >= 1e-6
gamma >= 1e-4
```

## 8.4 涌浪带（Swell band）

引擎为每个级联配置两套 JONSWAP 频谱（`spectra_[c*2]` 与 `spectra_[c*2+1]`，共 8 套），构成双谱设计。

**主谱 = 本地风浪**。`spectrumWindSpeed_[c*2]` / `spectrumFetch_[c*2]` 由 `setSeaState(seaState)` 按海况等级写入，U/F 全部来自 UI 海况；γ 较低、风区短，能量集中在短波高频，模拟当下海面的风浪。

**次级谱 = 长程涌浪**。独立于海况等级，固定配置为：

```text
windSpeed   = 5.0 m/s
fetch       ≈ 2.47e6 m（≈2470 km）
gamma       = 7.0
swell       = 0.8
spreadBlend = 0.4
windAngle   = 本级联主谱方向 + 40°（0.6981 rad）
```

该配置推得的峰角频率 `omega_p ≈ 0.4533 rad/s`（√(2π·9.81/300)），对应主波长 λ ≈ 300 m，落入 C0 长波带（256-2048 m）。方向相对主谱偏移 +40°，形成与本地风浪交叉的独立涌浪系统。

### 8.4.1 参数↔控件映射

| 滑块控件 | 内部字段 | 说明 |
| --- | --- | --- |
| Swell Intensity | `swellIntensity_` | 持久乘数，默认 0.3；`setSeaState` 中作用于次级谱 `scale * kCascadeScaleWeight[c] * swellIntensity_`，海况切换不吞并该值 |
| Swell Direction | `spectra_[c*2+1].windAngle` | 方向偏移（度），相对本级联主谱方向；`setSwellParams` 写入 |
| Swell Gamma | `spectra_[c*2+1].gamma` | 峰值增强系数，clamp 到 [1, 7]，非有限值回退 7.0 |
| Swell Wavelength | `spectrumFetch_[c*2+1]` | 滑块给出目标波长 λ，经 λ→fetch 逆公式反推 fetch 后写入（默认 300 m） |

### 8.4.2 λ→fetch 逆公式

给定目标波长 λ（clamp 到 [150, 1500] m，非有限值回退 300 m），先求峰角频率，再反推风区长度：

$$
\omega_p=
\sqrt{
\frac{2\pi g}{\lambda}
}
$$

$$
F=
\frac{g^2}{U_{\text{swell}}}
\left(
\frac{22}{\omega_p}
\right)^{1/0.33}
$$

其中 U_swell = 5.0 m/s（constexpr `kSwellWindSpeed`），g 为场景重力（global_.gravity，≤ 0 时回退 9.81）。`setSwellParams(intensity, directionOffsetDeg, gamma, wavelengthM)` 对全部 4 个次级槽位执行该推导，并调用 `markSpectrumDirty()` 触发频谱重建（重建触发条件见 §24.1，windSpeed/fetch/gamma/spreadBlend/swell 均需重建）。

示例（默认 λ = 300 m）：ω_p = √(2π·9.81/300) ≈ 0.4533 rad/s，F = (9.81²/5)·(22/0.4533)^(1/0.33) ≈ 2.47e6 m（≈2470 km）。

### 8.4.3 sigma_total 归一化

为把能量向长波倾斜（C0/C1 长波主导、C3 降噪，"大浪上骑小浪、峰谷分明"），级联权重从 `{1.1, 1.0, 1.4, 2.2}` 重新平衡为 `{1.29, 1.01, 0.65, 0.57}`（不是计划中的 `{1.8, 1.4, 0.9, 0.8}`）：

- **归一化模型是 m0 加权，不是简单 Σw²**：门禁实际对比 `sigmaTotal = sqrt(Σ_c w_c²·m0_c)`（m0 加权的平方和）与目标 `lastHs/4 × globalAmplitude`。因为 C0+C1 在 300 m 主峰处（post-C 谱，fetch 2.47e6）持有约 78% 的频带 m0，相对能量约为 C2+C3 的 19 倍，长波加权对总方差的抬升远快于 Σw² 的线性预测。
- 计划权重 `{1.8, 1.4, 0.9, 0.8}` 实测 **relErr = +0.634 失败**（Σw² 从 9.01 落到 6.65，但 sigmaTotal 反而 ×1.392 上升）。
- **Phase 2（能量重配，已落地）**：通过门禁的最终权重 = 原值 `{1.1, 1.0, 1.4, 2.2}` × **0.718（m0 加权归一化）** = `{1.29, 1.01, 0.65, 0.57}`，实测 **relErr ≈ +0.006**（<0.25 通过，sea state 2）。
- **Phase 3（泡沫激活，目标态）**：级联权重更新为 **`{1.0, 0.9, 1.1, 1.4}`**。m0 份额实测 `{7.9, 80.1, 11.5, 0.6}%`：C1 以 ~80% m0 主导，权重**不可升**（升则门禁必炸）；C3 权重 1.4 → σ_C3 = 0.056 × 2.46 ≈ **0.138 > 0.13（seaGate 阈值）** → **seaGate 打开，默认海况即出碎闪泡沫**。
- lambdaBar 不变（每级联均匀缩放抵消），绝对浪高降 ~28%，由 render-time wave scale 补偿，**不要**为提高绝对高度回调权重，**也不要**再从 Σw² 反推权重（该线性模型已被实测证伪）。
- 权威校验是 GPU 实测回读的 `sigmaTotal` 与目标 `lastHs/4 × globalAmplitude` 对比，相对误差 `|relErr| < 25%` 为通过标准（见 §46 自动验收测试）。

### 8.4.4 wave scale（render-time 位移缩放）

`wave_scale` 滑块（范围 0.5-3.0）**不是**频谱振幅倍率，而是 **render-time 位移缩放**：经 `uDisplacementScale` uniform 在顶点/片元着色器采样后相乘。

- 顶点：`return disp * uDisplacementScale;`，几何 Dx/Dy/Dz 同步缩放；法线/斜率跟随几何（frag 中 `slope += uDisplacementScale * (uSlopeWeight[c] * aNorm * s)`）。
- 泡沫**不缩放**（foam 累加不乘 uDisplacementScale，保持 Jacobian 物理语义，避免大 scale 下泡沫泛滥）。
- 频谱振幅 `uGlobalAmplitude` 固定 1.0，滑块**不再**改写它（sigma 门禁目标 `lastHs/4 × globalAmplitude` 依赖其 = 1.0）；wave scale 只放大渲染位移，不动频谱能量。

### 8.4.5 已知限制

FFT 海面在每 2048 m 重复一次（2048 m 周期）。这是 FFT 路线（用户明确选择 FFT-only）的固有代价，本设计未应用 Gerstner 平铺修复；Gerstner 仅以禁止/未来工作形式见 §48，未实施。

### 8.4.6 泡沫载体与阈值（Phase 3 / 3.5）

**泡沫的物理前提**是位移 Jacobian 压缩：

$$
J=(1+\lambda D_{xx})(1+\lambda D_{zz})-\lambda^2 D_{xz}^2
$$

该式在**短波（k 大）**上最易成立：位移导数 Dxx/Dzz/Dxz 的频谱量级随波数 k 增长，短碎浪最容易把 J 压到 1 以下，因此泡沫主载体放在 C3（主）与 C2（次级）。**Phase 3.5 把 C1/C2 的 choppy lambda 提陡（1.6/2.0 → 2.8/3.0），让 C1 长浪脊（64-256 m）也达到压缩阈值**，大浪卷上出现可见白沫；C0（256-2048 m）k 仍太小、不压缩，权重仅为残余。

- `kCascadeScaleWeight`：**`{1.0, 0.9, 1.1, 1.4}`**（m0 份额 `{7.9, 80.1, 11.5, 0.6}%`，C1 主导不可升；C3 权重 1.4 → σ_C3 ≈ 0.138 打开 seaGate(0.13) → 默认海况即出碎闪泡沫）。
- `kLambdaBase`：**`{1.3, 2.8, 3.0, 1.8}`**（C1/C2 提陡让压缩达阈值：C1 1.6→2.8（J_min ≈ 0.48，comp 13%→40%）、C2 2.0→3.0（J_min ≈ 0.16，comp 48%→80%）；C0 1.3、C3 1.8 保持，C3 仍为泡沫主载体）。
- **有效 λ clamp（Phase 3.5 新增）**：全局 lambda 滑块 × 级联 lambda 处 clamp：`effLambda = min(global · cascade, 4.0)`（lambdaX/lambdaZ 同理）。防用户拉满全局 slider（2.0）时 C2 有效 λ = 6.0 折叠（λ·Dxx = 1.31；C2 折叠阈值 ≈ 4.35）；默认路径（全局 1.0）零变化。
- `foamAddRate`：6 → **20**（泡沫积累速率，steady T* = 0.3125·addRate·S·crest·sea·curv 线性提升；C3 由 foamWeight 0.6 补偿饱和）。
- `kFoamWeights`：**`{0.4, 0.3, 1.0, 0.6}`**（C3 1.0→0.6 为饱和补偿：addRate 20 时 C3 T* = 6.25 饱和，降权防泡沫带过宽"海面全白"；C0 0.4、C1 0.3、C2 1.0 保持）。
- `foamCurvStart`：0.02 → **0.005**（C1 长浪脊 curvNorm ≈ 0.03 过关卡，curvMask 0.043→0.17，4× 开启；foamCurvFull 0.1 保持）。
- `jacobianThreshold`：0.55 → **0.8**，注意是**提高**不是降低：compression=(thr−J)/thr，阈值越高弱压缩越易出泡沫；0.8 在滑块范围 [0.5, 1.0] 内。
- `foamCrestGate`：0.4 → **0.25**（crestMask smoothstep 加宽垂直泡沫带）。
- **compression³→²（Phase 3.5 唯一 shader 改动）**：assemble.comp 中 compression 由**三次方改为平方**：中等压缩（raw 0.22+）也出泡沫，泡沫带更宽（用户要"看得见"）。注意单独不生效（comp² = 0.017 < minComp 0.05），可见性依赖 λ 提陡（C1/C2 的 2.8/3.0）。

**泡沫数学证明验收**（替代截图门禁，agent 可执行）：从运行日志 phase7 读 per-cascade max Dxx/Dzz/Dxz，计算 `J_min_c = (1−λ_c·Dxx)(1−λ_c·Dzz)−λ_c²·Dxz²`（λ = {1.3, 2.8, 3.0, 1.8}）。Phase 3 断言 `J_min_C3 < 0.8`（λ_C3 = 1.8 仍成立，泡沫确实产生）；**Phase 3.5 新增断言 T*_C1 > 0.2**（保守 curvMask 0.17：T*_C1 = 0.3125·20·S·0.17·crest(1)·sea(1)，max-Dxx texel），并验证泡沫沿 crest **≥ 2 个 C1 texel**（≥ 4 m），防"crest-tip 细丝不可见"；C0 仍不压缩（λ 1.3）。

---

# 9. 有限水深 TMA 修正

定义：

$$
\omega_h=
\omega
\sqrt{
\frac{h}{g}
}
$$

修正函数：

$$
\phi(\omega_h)=
\begin{cases}
\frac12\omega_h^2,
& \omega_h\leq1\\
1-\frac12(2-\omega_h)^2,
&1<\omega_h<2\\
1,
&\omega_h\geq2
\end{cases}
$$

最终：

$$
S_{\text{TMA}}(\omega)=
S'(\omega)\phi(\omega_h)
$$

该修正不能省略，否则有限水深条件下低频能量不正确。

---

# 10. 方向扩散

频谱不能在所有方向上均匀分布。

## 10.1 基础方向

风向：

$$
\theta_w
$$

当前频率方向：

$$
\theta
$$

方向差必须映射到：

$$
[-\pi,\pi]
$$

记：

$$
\Delta\theta=
\operatorname{wrapPi}
(\theta-\theta_w)
$$

---

## 10.2 频率相关集中指数

设：

$$
q=
\frac{\omega}{\omega_p}
$$

使用：

$$
s_{\text{base}}=
\begin{cases}
6.97q^5,&q\leq1\\
9.77q^{-2.5},&q>1
\end{cases}
$$

加入涌浪集中：

$$
s=
s_{\text{base}}
+
16\tanh(q)
\cdot\text{swell}^2
$$

---

## 10.3 Cosine-2s 分布

$$
D_{\text{focused}}(\theta)=
C(s)
\left|
\cos
\left(
\frac{\Delta\theta}{2}
\right)
\right|^{2s}
$$

(C(s)) 是归一化系数。

允许使用 Gamma 函数计算精确归一化：

$$
C(s)=
\frac{
2^{2s-1}
\Gamma(s+1)^2
}{
\pi\Gamma(2s+1)
}
$$

若 GLSL 中不实现 Gamma 函数，则 CPU 预计算或使用数值近似。

宽方向分布：

$$
D_{\text{broad}}(\theta)=
\frac{2}{\pi}
\cos^2(\Delta\theta)
$$

最终方向分布：

$$
D(\theta)=
\operatorname{mix}
\left(
D_{\text{broad}},
D_{\text{focused}},
\text{spreadBlend}
\right)
$$

要求：

```text
spreadBlend ∈ [0,1]
```

---

# 11. 短波衰减

防止高波数部分能量无限增长：

$$
F_{\text{short}}(k)=
\exp
\left[
-l^2k^2
\right]
$$

其中：

```text
l = shortWaveFade
```

最终角频率方向频谱：

$$
S_{\text{final}}
=

S_{\text{TMA}}
\cdot
D(\theta)
\cdot
F_{\text{short}}(k)
\cdot
w_c(k)
$$

若每级联使用两个频谱：

$$
S_c=
S_{c,A}+S_{c,B}
$$

两个频谱可用于：

```text
A = 当前主风浪
B = 不同方向的涌浪或旧风场
```

---

# 12. 从角频率频谱转换到波数频谱

二维极坐标下：

$$
d^2k=k,dk,d\theta
$$

因此从 (S(\omega,\theta)) 转换为波数密度：

$$
P(\mathbf{k})=
S(\omega,\theta)
\frac{
\left|
\frac{d\omega}{dk}
\right|
}{
k
}
$$

考虑离散频域单元面积：

$$
\Delta A_k=
(\Delta k)^2
$$

每个频率模式的离散能量：

$$
E(\mathbf{k})=
P(\mathbf{k})
(\Delta k)^2
$$

初始复振幅：

$$
H_0(\mathbf{k})=
\xi(\mathbf{k})
\sqrt{
E(\mathbf{k})
}
$$

其中：

$$
\xi=
\frac{\xi_r+i\xi_i}{\sqrt2}
$$

如果最终波浪幅度整体不符合预期，只允许通过：

```text
spectrum scale
global amplitude
```

调整，不能随意改变公式中的 (k)、(\Delta k) 或导数项。

---

# 13. Hermitian 共轭对称

为了让逆 FFT 后的空间结果是实数，必须满足：

$$
H(-\mathbf{k})=
H^*(\mathbf{k})
$$

初始化分为两个 Pass。

## Pass A：生成 H0

每个 texel只写：

```text
RG = H0(k)
BA = 0
```

## Pass B：共轭打包

镜像坐标：

$$
x_m=(N-x)\bmod N
$$

$$
y_m=(N-y)\bmod N
$$

读取：

$$
H_0(-\mathbf{k})
$$

写入：

```text
RG = H0(k)
BA = conjugate(H0(-k))
```

禁止在同一个 Pass 中一边写随机频谱、一边读取镜像位置。那会产生线程执行顺序依赖。

两个 Pass 之间必须：

```text
glMemoryBarrier(
    GL_SHADER_IMAGE_ACCESS_BARRIER_BIT
)
```

---

# 14. 时间演化

时间频谱：

$$
H(\mathbf{k},t)=
H_0(\mathbf{k})
e^{i\omega t}
+
H_0^*(-\mathbf{k})
e^{-i\omega t}
$$

欧拉形式：

$$
e^{i\phi}=
\cos\phi+i\sin\phi
$$

为了实现精确循环，定义：

$$
\omega_0=
\frac{2\pi}{T_{\text{repeat}}}
$$

量化角频率：

$$
\omega_q=
\operatorname{round}
\left(
\frac{\omega}{\omega_0}
\right)
\omega_0
$$

相位：

$$
\phi=
\omega_q
\cdot
t
\cdot
\text{timeScale}
$$

建议：

```text
repeatTime = 200 s
timeScale  = 1
```

量化后：

$$
H(\mathbf{k},t+T_{\text{repeat}})
\approx
H(\mathbf{k},t)
$$

禁止使用每帧累积相位的方式：

```text
phase += omega * deltaTime
```

应始终从绝对时间计算相位，避免长期浮点漂移。

---

# 15. 位移频谱

令：

$$
\hat{\mathbf{k}}=
\frac{\mathbf{k}}{k}
$$

海面垂直位移频谱：

$$
Y(\mathbf{k},t)=
H(\mathbf{k},t)
$$

令：

$$
iH=
iH(\mathbf{k},t)
$$

若：

$$
H=a+ib
$$

则：

$$
iH=-b+ia
$$

水平位移：

$$
X(\mathbf{k},t)=
-i
\frac{k_x}{k}
H(\mathbf{k},t)
$$

$$
Z(\mathbf{k},t)=
-i
\frac{k_z}{k}
H(\mathbf{k},t)
$$

符号可以根据坐标系整体取反，但必须保证：

* X 和 Z 使用相同约定；
* 波峰挤压方向正确；
* 不出现整体发散。

定义水平位移强度：

```text
lambdaX
lambdaZ
```

最终空间位移：

$$
\mathbf{D}=
(
\lambda_xD_x,
D_y,
\lambda_zD_z
)
$$

建议初始：

```text
lambdaX = 1
lambdaZ = 1
```

---

# 16. 斜率和位移导数频谱

高度斜率：

$$
S_x=
\frac{\partial Y}{\partial x}
=

ik_xH
$$

$$
S_z=
\frac{\partial Y}{\partial z}
=

ik_zH
$$

水平位移导数：

$$
D_{xx}=
\frac{\partial D_x}{\partial x}
=

-\frac{k_x^2}{k}H
$$

$$
D_{zz}=
\frac{\partial D_z}{\partial z}
=

-\frac{k_z^2}{k}H
$$

交叉导数：

$$
D_{xz}=
\frac{\partial D_x}{\partial z}
=

-\frac{k_xk_z}{k}H
$$

在该势场构造下：

$$
D_{xz}=D_{zx}
$$

计算这些导数时必须继续处理：

```text
k < 1e-6 -> 所有值为 0
```

---

# 17. 两个实信号打包到一个复信号

如果 (A(\mathbf{k})) 和 (B(\mathbf{k})) 都是满足 Hermitian 对称的频谱，则可以构造：

$$
C(\mathbf{k})=
A(\mathbf{k})+
iB(\mathbf{k})
$$

若：

$$
A=a_r+ia_i
$$

$$
B=b_r+ib_i
$$

则：

$$
C=
(a_r-b_i)
+
i(a_i+b_r)
$$

所以 GPU 打包函数逻辑为：

```text
packed.real = A.real - B.imag
packed.imag = A.imag + B.real
```

逆 FFT 后：

```text
IFFT(C).real = 空间场 A
IFFT(C).imag = 空间场 B
```

通过该方法，一个 RG 复数可以承载两个实数空间场。

一个 RGBA texel 又可承载两个复数，因此一个 RGBA slice 可以同时变换四个实数场。

---

# 18. Fourier texture 的精确布局

每级联占两个 layer。

## Layer `cascade × 2`

```text
RG：
    real field A = Dx
    real field B = Dz

BA：
    real field A = Dy
    real field B = Dxz
```

即频域写入：

```text
RG = packRealSignals(Dx, Dz)
BA = packRealSignals(Dy, Dxz)
```

逆 FFT 后：

```text
R = Dx
G = Dz
B = Dy
A = Dxz
```

---

## Layer `cascade × 2 + 1`

```text
RG：
    real field A = Sx
    real field B = Sz

BA：
    real field A = Dxx
    real field B = Dzz
```

逆 FFT 后：

```text
R = Sx
G = Sz
B = Dxx
A = Dzz
```

最终每级联获得：

```text
Dx
Dy
Dz
Sx
Sz
Dxx
Dzz
Dxz
```

这足够计算位移、法线和 Jacobian。

---

# 19. 一维逆 FFT 设计

每行或每列长度为：

```text
N = 1024
```

采用：

```text
Radix-2
Decimation In Time
Shared Memory
Bit-Reversed Input
```

Compute Shader：

```text
local_size_x = 512
local_size_y = 1
local_size_z = 1
```

一个 workgroup 处理：

```text
一条长度 1024 的行或列
一个 texture array layer
```

每个线程处理两个元素。

Dispatch 维度建议：

## 水平 FFT

```text
groupCountX = 1
groupCountY = 1024
groupCountZ = 8
```

对应：

```text
workgroup.y = row
workgroup.z = array layer
```

## 垂直 FFT

```text
groupCountX = 1
groupCountY = 1024
groupCountZ = 8
```

对应：

```text
workgroup.y = column
workgroup.z = array layer
```

垂直 Pass 读取坐标时交换 X/Y。

---

# 20. Shared Memory 布局

每个 workgroup：

```text
shared vec4 fftData[1024]
```

每个 `vec4`：

```text
RG = complex 0
BA = complex 1
```

512 个线程分别读取：

```text
index0 = localThread
index1 = localThread + 512
```

加载前执行位反转。

十位 bit reversal：

```text
reversed =
reverseBits(index) >> (32 - 10)
```

写入：

```text
fftData[reversed(index0)] = input[index0]
fftData[reversed(index1)] = input[index1]
```

之后：

```text
barrier()
```

---

# 21. 蝶形阶段

共 10 个阶段：

```text
length = 2, 4, 8, ... 1024
```

每阶段：

```text
half = length / 2
butterfly = localThread
block = butterfly / half
j = butterfly % half

indexA = block × length + j
indexB = indexA + half
```

逆 FFT twiddle：

$$
W=
e^{+i2\pi j/\text{length}}
$$

即：

$$
W=
\cos\theta+i\sin\theta
$$

$$
\theta=
\frac{
2\pi j
}{
\text{length}
}
$$

蝶形：

$$
u=A
$$

$$
v=B\cdot W
$$

$$
A'=u+v
$$

$$
B'=u-v
$$

对 RG 和 BA 两组复数分别执行复乘。

每个阶段后必须：

```text
memoryBarrierShared()
barrier()
```

禁止省略任意一次 barrier。

---

# 22. FFT 归一化

固定使用标准逆变换归一化。

每完成一维逆 FFT：

$$
x_n=
\frac1N
\sum_{k=0}^{N-1}
X_k
e^{+i2\pi kn/N}
$$

因此：

* 水平 Pass 结束乘 (1/N)；
* 垂直 Pass 结束再乘 (1/N)。

二维总归一化：

$$
\frac1{N^2}
$$

不得一边使用归一化 FFT，一边按照未归一化结果调频谱强度。

如果执行模型选择只在垂直 Pass 最后乘：

$$
1/N^2
$$

也允许，但必须全项目统一。

---

# 23. 中心频谱重排

波数网格将零频放在纹理中央，因此逆 FFT 后需要乘：

$$
(-1)^{x+y}
$$

即：

```text
if ((x + y) is odd)
    value = -value
```

该操作只执行一次。

建议放在最终 `AssembleMaps` Pass 中。

典型错误：

* 未执行：空间场出现棋盘式相位；
* 执行两次：等于没有执行；
* 只按 X 执行：结果沿一个方向交错。

---

# 24. 每帧 GPU Pass 顺序

## 24.1 仅参数变化时

```text
Pass 1：InitializeSpectrum
Barrier
Pass 2：PackConjugates
Barrier
```

以下参数变化时必须重建：

```text
seed
windSpeed
windDirection
fetch
spectrum scale
gamma
spreadBlend
swell
shortWaveFade
water depth
cascade physical size
cascade wave-number band
```

以下参数变化不需要重建：

```text
timeScale
lambda
foam 参数
渲染材质参数
距离衰减参数
```

---

## 24.2 每帧

```text
Pass 3：UpdateSpectrum
Barrier

Pass 4：Horizontal IFFT
Barrier

Pass 5：Vertical IFFT
Barrier

Pass 6：AssembleMaps
Barrier

Generate displacementFoam mipmaps
Generate slopeData mipmaps

Texture fetch barrier

Render ocean
```

OpenGL Barrier：

```text
计算 Pass 之间：
GL_SHADER_IMAGE_ACCESS_BARRIER_BIT

SSBO 更新后：
GL_SHADER_STORAGE_BARRIER_BIT

渲染前：
GL_SHADER_IMAGE_ACCESS_BARRIER_BIT
|
GL_TEXTURE_FETCH_BARRIER_BIT
```

不能依赖驱动隐式同步。

---

# 25. Assemble Maps

从两个 FFT layer 读取空间结果。

对每个级联：

```text
fft0 = layer cascade×2
fft1 = layer cascade×2+1
```

解码：

```text
Dx  = fft0.r
Dz  = fft0.g
Dy  = fft0.b
Dxz = fft0.a

Sx  = fft1.r
Sz  = fft1.g
Dxx = fft1.b
Dzz = fft1.a
```

乘中心重排符号：

```text
sign = ((x+y)&1) ? -1 : 1
```

全部字段乘 `sign`。

---

# 26. Choppy 位移

最终位移：

$$
D_x'=\lambda_xD_x
$$

$$
D_y'=D_y
$$

$$
D_z'=\lambda_zD_z
$$

写入：

```text
displacementFoam.rgb =
(
    lambdaX × Dx,
    Dy,
    lambdaZ × Dz
)
```

`lambda=0` 时海面应只有上下起伏。

随着 lambda 增大：

* 波峰变尖；
* 前后坡面不再对称；
* Jacobian 更容易降低；
* 泡沫增加。

初始范围：

```text
lambda ∈ [0, 2]
```

超过 2 后容易出现过量折叠。

---

# 27. Jacobian

水平映射：

$$
\mathbf{x}'=
\mathbf{x}+
\lambda\mathbf{D}(\mathbf{x})
$$

Jacobian：

$$
J=
\left(
1+\lambda_xD_{xx}
\right)
\left(
1+\lambda_zD_{zz}
\right)
-

\lambda_x\lambda_zD_{xz}^2
$$

解释：

```text
J ≈ 1：局部面积接近原值
J < 1：局部压缩
J ≈ 0：接近折叠
J < 0：映射发生翻折
```

泡沫不应直接依据高度生成，而应依据 Jacobian 的压缩或折叠程度生成。

---

# 28. 斜率修正

原始斜率：

```text
Sx
Sz
```

水平挤压会改变局部参数化，可以使用：

$$
S_x'=
\frac{
S_x
}{
1+\left|\lambda_xD_{xx}\right|
}
$$

$$
S_z'=
\frac{
S_z
}{
1+\left|\lambda_zD_{zz}\right|
}
$$

或者向量形式：

$$
\mathbf{S}'=
\frac{
\mathbf{S}
}{
1+
\left|
\lambda\mathbf{D}'
\right|
}
$$

写入：

```text
slopeData.rg = correctedSlope
```

---

# 29. 动态泡沫

泡沫保存在：

```text
displacementFoam.a
```

每帧读取旧泡沫：

$$
F_{\text{old}}
$$

帧率无关衰减：

$$
F_{\text{decayed}}=
F_{\text{old}}
e^{-r_{\text{decay}}\Delta t}
$$

定义压缩量：

$$
C=
\max
\left(
0,
J_{\text{threshold}}-J
\right)
$$

只有当：

$$
C>C_{\min}
$$

才新增泡沫：

$$
F_{\text{new}}=
F_{\text{decayed}}
+
r_{\text{add}}
(C-C_{\min})
$$

最终：

$$
F=
\operatorname{clamp}
(F_{\text{new}},0,1)
$$

建议初值：

```text
jacobianThreshold = 0.75
minimumCompression = 0.02
foamAddRate = 1.5
foamDecayRate = 0.35
```

每级联可设置不同贡献权重：

```text
Cascade 0 foam weight = 0.2
Cascade 1 foam weight = 0.6
Cascade 2 foam weight = 1.0
Cascade 3 foam weight = 0.5
```

大尺度涌浪不应全表面泛白，小尺度噪声也不应持续制造密集泡沫。

---

# 30. Mipmap

Assemble Pass 后：

```text
glGenerateTextureMipmap(displacementFoam)
glGenerateTextureMipmap(slopeData)
```

生成 mip 前必须完成 image barrier。

位移纹理的 mip 主要用于：

* 远距离低频位移采样；
* 防止小波高频闪烁。

斜率 mip 用于：

* 远距离法线抗锯齿；
* 降低地平线 shimmering。

泡沫 alpha 跟随位移纹理一起生成 mip。

---

# 31. 世界坐标采样

每级联 FFT 结果在物理空间上以 (L_c) 周期重复。

世界坐标：

```text
worldXZ
```

级联 UV：

$$
uv_c=
\operatorname{fract}
\left(
\frac{
worldXZ
}{
L_c
}
\right)
$$

禁止所有级联使用相同 UV 比例。

四级联位移合成：

$$
D=
\sum_{c=0}^{3}
w_c^{\text{disp}}
D_c(uv_c)
$$

斜率：

$$
S=
\sum_{c=0}^{3}
w_c^{\text{slope}}
S_c(uv_c)
$$

泡沫：

$$
F=
\operatorname{saturate}
\left[
\sum_{c=0}^{3}
w_c^{\text{foam}}
F_c(uv_c)
-b_c
\right]
$$

其中 (b_c) 是每级联泡沫偏移阈值。

---

# 32. 海面基础网格

使用相机周围的规则平面。

建议：

```text
基础尺寸：512 m × 512 m
基础分段：128 × 128
```

海面对象每帧跟随相机 XZ：

```text
oceanOrigin.x =
floor(camera.x / snapSize) × snapSize

oceanOrigin.z =
floor(camera.z / snapSize) × snapSize
```

Y 固定为海平面。

必须使用网格跟随或投影网格，否则有限平面边界会暴露。

CPU 包围盒必须足够大：

```text
Y 范围至少 ±100 m
XZ 范围包含完整海面 patch
```

---

# 33. Tessellation

使用：

```text
Vertex Shader
Tessellation Control Shader
Tessellation Evaluation Shader
Fragment Shader
```

每个 patch：

```text
3 个控制点
```

曲面细分目标是保持近似屏幕空间边长。

对一条世界空间边：

$$
l_w=
\left|
p_1-p_0
\right|
$$

边中心到相机距离：

$$
d=
\left|
\frac{p_0+p_1}{2}
-C
\right|
$$

近似屏幕尺度：

$$
t=
\frac{
l_w H
}{
l_{\text{target}}
d^\beta
}
$$

其中：

```text
H = viewport height
targetEdgePixels = 10–16
beta = 1.1–1.3
```

最终：

$$
t=
\operatorname{clamp}
(t,1,t_{\max})
$$

建议：

```text
tessellation max = 32
```

不要直接使用硬件最大 64，除非 GPU 性能验证通过。

---

# 34. Tessellation Evaluation 位移

Tessellation Evaluation Shader 中：

1. 对 patch 顶点插值；
2. 转到世界空间；
3. 用世界空间 XZ 采样四级联；
4. 合成位移；
5. 应用距离衰减；
6. 加到世界位置；
7. 转到裁剪空间。

不得在 Tessellation Control Shader 中采样位移。

---

# 35. 远距离位移衰减

地平线附近的大量小尺度位移会造成闪烁。

对世界距离：

$$
d=
\left|
worldXZ-cameraXZ
\right|
$$

为每个级联设置独立衰减。

例如：

```text
Cascade 0：不衰减或 4000 m 后衰减
Cascade 1：1500–3000 m
Cascade 2：500–1500 m
Cascade 3：100–500 m
```

平滑衰减：

$$
a_c=
1-
\operatorname{smoothstep}
(d_{\text{start},c},
d_{\text{end},c},
d)
$$

最终：

$$
D=
\sum a_cD_c
$$

斜率也应独立衰减：

$$
S=
\sum a_c^{\text{normal}}S_c
$$

---

# 36. 法线重建

由斜率：

$$
N=
\operatorname{normalize}
(-S_x,1,-S_z)
$$

其中：

```text
Sx = ∂Y/∂X
Sz = ∂Y/∂Z
```

法线强度：

$$
S\leftarrow
S\cdot
\text{normalStrength}
$$

建议：

```text
normalStrength = 1
```

不能再叠一张随机法线图冒充频谱细节。所有主要波面法线必须来自 slopeData。

---

# 37. Fresnel

水折射率：

$$
\eta=1.33
$$

基础反射率：

$$
F_0=
\left(
\frac{
\eta-1
}{
\eta+1
}
\right)^2
$$

数值约为：

$$
F_0\approx0.020
$$

Schlick：

$$
F=
F_0+
(1-F_0)
(1-\max(N\cdot V,0))^5
$$

最终：

* 正视水面时主要看到水体散射；
* 掠射角主要看到环境反射。

---

# 38. Beckmann 微表面高光

半角向量：

$$
H=
\frac{L+V}{|L+V|}
$$

定义：

$$
\mu=N\cdot H
$$

Beckmann 分布：

$$
D(H)=
\frac{
\exp
\left[
\frac{
\mu^2-1
}{
\alpha^2\mu^2
}
\right]
}{
\pi\alpha^2\mu^4
}
$$

其中：

```text
alpha = roughness
```

要求：

```text
roughness >= 0.01
NdotH >= 1e-4
```

几何遮蔽可使用 Smith-Beckmann 近似。

定义：

$$
a=
\frac{
H\cdot S
}{
\alpha
\sqrt{
1-(H\cdot S)^2
}
}
$$

近似遮蔽函数：

$$
\Lambda(a)=
\begin{cases}
\frac{
1-1.259a+0.396a^2
}{
3.535a+2.181a^2
},
&a<1.6\\
0,
&a\geq1.6
\end{cases}
$$

分别计算视线和光线：

$$
G=
\frac{
1
}{
1+\Lambda(V)+\Lambda(L)
}
$$

镜面项：

$$
f_s=
\frac{
F D G
}{
4
(N\cdot V)
(N\cdot L)
}
$$

所有点积必须限制为非负。

---

# 39. 环境反射

反射方向：

$$
R=
\operatorname{reflect}(-V,N)
$$

采样 HDR cubemap：

$$
C_{\text{env}}=
\operatorname{textureLod}
(
environmentMap,
R,
lod
)
$$

LOD 可由 roughness 控制：

$$
lod=
roughness
\cdot
maxEnvironmentMip
$$

反射项：

$$
C_{\text{reflection}}=
F
C_{\text{env}}
\cdot
environmentStrength
$$

---

# 40. 波峰散射

这不是严格体积光学，而是用于模拟波峰透光和水体内部散射的近似。

当前波峰高度：

$$
h_p=
\max(D_y,0)
$$

背光关系：

$$
B=
\max(
L\cdot(-V),
0
)^4
$$

波峰朝光背面：

$$
P=
\left(
0.5-
0.5L\cdot N
\right)^3
$$

波峰散射：

$$
k_1=
wavePeakStrength
\cdot
h_p
\cdot
B
\cdot
P
$$

视角散射：

$$
k_2=
viewScatterStrength
\cdot
\max(V\cdot N,0)^2
$$

受光散射：

$$
k_3=
lightScatterStrength
\cdot
\max(N\cdot L,0)
$$

最终散射：

$$
C_{\text{scatter}}=
(k_1+k_2+k_3)
C_{\text{water}}
C_{\text{sun}}
$$

可加入一个低强度气泡基础项：

$$
C_{\text{bubble}}=
bubbleDensity
\cdot
bubbleColor
$$

---

# 41. 泡沫着色

最终泡沫值：

$$
F_{\text{foam}}\in[0,1]
$$

泡沫会提高粗糙度：

$$
\alpha_{\text{effective}}=
\alpha+
F_{\text{foam}}
\cdot
foamRoughnessAdd
$$

建议：

```text
foamRoughnessAdd = 0.4
```

基础水色：

$$
C_{\text{waterFinal}}=
(1-F)
C_{\text{scatter}}
+
C_{\text{specular}}
+
C_{\text{reflection}}
$$

最终颜色：

$$
C=
\operatorname{mix}
(
C_{\text{waterFinal}},
C_{\text{foam}},
F_{\text{foam}}
)
$$

泡沫颜色不能使用纯白：

```text
建议线性色（Phase 3 P9 提亮；新鲜白帽反照率 ~0.5，游戏普遍更亮）：
(0.85, 0.87, 0.85)
老化泡沫（P5） = 新鲜色 × 0.55（灰，反照率 ~0.22，光谱平坦）
```

可根据曝光调整。

---

# 42. CPU 参数结构

## 全局模拟参数

```text
fftSize
gravity
waterDepth
repeatTime
timeScale
seed
lambdaX
lambdaZ
globalAmplitude
```

## 每级联

```text
physicalLength
minimumWavelength
maximumWavelength
displacementWeight
slopeWeight
foamWeight
displacementFadeStart
displacementFadeEnd
normalFadeStart
normalFadeEnd
```

## 每频谱

```text
enabled
scale
windSpeed
windDirectionRadians
fetch
gamma
spreadBlend
swell
shortWaveFade
```

## 泡沫

```text
jacobianThreshold
minimumCompression
foamAddRate
foamDecayRate
foamColor
foamRoughnessAdd
```

## 渲染

```text
normalStrength
roughness
environmentStrength
waterScatterColor
wavePeakStrength
viewScatterStrength
lightScatterStrength
bubbleDensity
bubbleColor
sunIrradiance
```

---

# 43. 参数更新机制

维护两个 dirty flag：

```text
spectrumDirty
resourceDirty
```

## resourceDirty

以下变化触发：

```text
FFT size
cascade count
texture format
```

处理：

```text
等待 GPU 安全点
释放旧资源
创建新资源
标记 spectrumDirty
```

## spectrumDirty

以下变化触发：

```text
频谱参数
水深
重力
seed
级联长度
波长范围
```

处理：

```text
上传 SSBO
InitializeSpectrum
PackConjugates
spectrumDirty = false
```

不得因为：

```text
time
deltaTime
相机移动
太阳移动
```

重建初始频谱。

---

# 44. 调试视图

必须实现以下模式：

```text
Final
Initial Spectrum Magnitude
Animated Spectrum Magnitude
Displacement X
Displacement Y
Displacement Z
Slope X
Slope Z
Dxx
Dzz
Dxz
Jacobian
Compression
Foam
Cascade 0
Cascade 1
Cascade 2
Cascade 3
Normal
Fresnel
Specular
Scatter
Environment Reflection
Tessellation Level
```

频谱幅值使用对数显示：

$$
v=
\log(1+s|H|)
$$

有正负的空间字段使用中心灰：

```text
negative -> dark
zero     -> 0.5 gray
positive -> bright
```

NaN 或 Inf：

```text
输出纯洋红色
```

---

# 45. 实施阶段

## Phase 1：频谱参数与 GPU 资源

完成：

* 四级联参数；
* 八套频谱参数；
* 所有纹理；
* SSBO；
* 资源检查；
* 销毁逻辑。

验收：

```text
所有纹理尺寸和 layer 数正确
OpenGL 无错误
显存稳定
纹理可在调试器中查看
```

---

## Phase 2：初始 JONSWAP 频谱

完成：

* 波数网格；
* 色散；
* JONSWAP；
* TMA；
* 方向扩散；
* 短波衰减；
* 高斯复数；
* 波数区间权重。

验收：

```text
频谱不是全零
零频为零
固定 seed 完全可重复
不同 seed 结果不同
波能沿风向集中
四级联频率范围不同
无 NaN/Inf
```

---

## Phase 3：Hermitian 打包

完成：

* 镜像坐标；
* 共轭读取；
* RGBA 打包。

验收：

随机抽样检查：

$$
H(-k)=H^*(k)
$$

允许误差：

```text
< 1e-5，RGBA32F
```

---

## Phase 4：单频 FFT 验证

先不要运行完整频谱。

手工仅设置一个频率模式。

验收：

```text
二维逆 FFT 后是规则正弦波
方向与频率坐标一致
没有棋盘格
没有转置错误
振幅符合归一化约定
```

若单频测试不通过，禁止继续。

---

## Phase 5：通用 GPU 二维 IFFT

完成：

* 位反转；
* 10 阶蝶形；
* 水平 Pass；
* 垂直 Pass；
* RGBA 双复数处理；
* 归一化；
* Barrier。

验收：

```text
与 CPU 小尺寸参考 FFT 对比
N=8、16 或 32 时误差通过
再切换到 N=1024
```

允许实现临时小尺寸测试版本，但最终严格模式必须恢复 1024。

---

## Phase 6：时间演化

完成：

* 绝对时间相位；
* 色散量化；
* 双向复频谱传播。

验收：

```text
波浪连续运动
没有每隔数秒跳变
改变 timeScale 只改变速度
t=0 与 t=repeatTime 接近一致
```

---

## Phase 7：位移和导数打包

完成：

* Dx；
* Dy；
* Dz；
* Sx；
* Sz；
* Dxx；
* Dzz；
* Dxz；
* 两实信号复数打包；
* 八个 FFT layer。

验收：

```text
每个字段可单独显示
Dy 连续
Dx/Dz 与传播方向一致
斜率与高度变化一致
无通道串扰
```

---

## Phase 8：四级联合成

完成：

* 独立波长范围；
* 独立 UV；
* 独立权重；
* 重叠区平滑。

验收：

```text
逐层启用时尺度明显不同
全开后没有明显频率空洞
没有某个波长被过度放大
没有四层相同图案重复
```

---

## Phase 9：水平挤压和 Jacobian

完成：

* lambda；
* 水平位移；
* Jacobian；
* slope 修正。

验收：

```text
lambda=0 时波形较圆
lambda 增大后波峰变尖
Jacobian 在尖锐波峰处下降
不存在整个海面统一漂移
```

---

## Phase 10：动态泡沫

完成：

* 读取上一帧 foam；
* 帧率无关衰减；
* Jacobian 泡沫新增；
* 每级联权重；
* foam mip。

验收：

```text
泡沫只在压缩/折叠区形成
停止新增后会逐渐消失
30 FPS 与 144 FPS 下寿命近似一致
泡沫不会随机覆盖整张海面
```

---

## Phase 11：海面网格与 Tessellation

完成：

* 相机跟随网格；
* Tessellation factor；
* TES 位移；
* 远距离衰减；
* bounds。

验收：

```text
近处几何密度高
远处几何密度低
相机移动无海面边界
无裂缝
无爆面
无错误剔除
```

---

## Phase 12：水体着色

完成：

* slope 法线；
* Fresnel；
* Beckmann；
* Smith masking；
* 环境反射；
* 波峰散射；
* 泡沫混合。

验收：

```text
正视角反射弱
掠射角反射强
roughness 控制高光宽度
背光波峰更亮
泡沫更粗糙且颜色独立
```

---

## Phase 13：调试和性能

完成：

* 所有 debug mode；
* GPU timer query；
* 显存统计；
* OpenGL error 检查；
* NaN 检查。

记录：

```text
Spectrum Update GPU time
Horizontal FFT GPU time
Vertical FFT GPU time
Assemble GPU time
Mip Generation GPU time
Ocean Draw GPU time
Total GPU time
```

---

# 46. 自动验收测试

## 46.1 Flat Ocean

所有频谱 scale 设为 0。

必须满足：

```text
位移为 0
斜率为 0
法线为 (0,1,0)
旧泡沫逐渐归零
```

---

## 46.2 Determinism

相同：

```text
seed
频谱参数
级联参数
```

初始频谱 hash 必须相同。

---

## 46.3 Repeatability

比较：

```text
t = 0
t = repeatTime
```

最大位移误差建议：

```text
RGBA32F < 1e-3
RGBA16F < 2e-2
```

---

## 46.4 Hermitian

随机抽取至少 1024 个频点：

$$
|H(-k)-H^*(k)|<\epsilon
$$

---

## 46.5 FFT Reference

对小尺寸随机复数输入：

```text
GPU IFFT
CPU 朴素 IDFT
```

比较最大误差。

GPU FFT 在该测试通过前不能用于完整海洋。

---

## 46.6 Frame-Rate Foam

分别以固定：

```text
1/30 s
1/60 s
1/144 s
```

运行相同模拟时间。

泡沫总量差异应控制在合理范围内。

---

## 46.7 Resource Stability

持续运行 10 分钟：

```text
纹理数量不增长
Buffer 数量不增长
显存不持续增长
OpenGL error 为零
CPU 内存不持续增长
```

---

# 47. 典型错误定位

## 海面全平

检查：

```text
频谱 scale
SSBO binding
image layer binding
spectrumDirty 是否执行
IFFT 归一化
中心重排
位移纹理是否写入
```

## 海面爆炸

检查：

```text
k=0 除法
omega=0 除法
Gamma/方向归一化
FFT twiddle 符号
遗漏 barrier
错误 texture format
未执行 1/N² 归一化
```

## 棋盘格

检查：

```text
(-1)^(x+y)
```

是否缺失或执行两次。

## 波浪方向错误

检查：

```text
atan2(kz,kx)
世界坐标 XZ
Dx/Dz 符号
wind angle 定义
```

## 位移周期特别明显

检查：

```text
四级联是否使用不同 L
波数范围是否分离
是否错误使用相同 UV
是否只启用了一个方向
```

## 泡沫覆盖全海面

检查：

```text
Jacobian 公式
lambda
threshold
foamAddRate
Dxx/Dzz/Dxz 通道
FFT 归一化
```

## 泡沫永不消失

检查：

```text
是否读取旧 alpha
decay 是否乘 deltaTime
是否每帧都在大量新增
```

## 远处闪烁

检查：

```text
slope mip
displacement mip
cascade distance fade
tessellation factor
高频级联衰减距离
```

---

# 48. 禁止执行模型自行降级

执行模型不得：

* 将 FFT 改为 Gerstner waves；
* 将四级联减少为一级；
* 将 1024 默认改成 256；
* 删除次频谱；
* 删除 TMA；
* 删除方向扩散；
* 删除水平位移；
* 删除位移导数；
* 用高度阈值替代 Jacobian；
* 用噪声贴图生成泡沫；
* 用普通法线贴图替代频谱斜率；
* 将主要计算搬到 CPU；
* 为了“先看到效果”写不可复用的假实现；
* 留下空 Pass；
* 留下 TODO；
* 在未通过单频 FFT 测试前继续实现完整海洋。

---

# 49. 最终完成定义

只有同时满足以下条件才算完成：

```text
[ ] 4 个 1024×1024 级联
[ ] 8 套 JONSWAP 参数
[ ] 有限水深色散
[ ] TMA 修正
[ ] 方向扩散
[ ] 高斯初始复频谱
[ ] Hermitian 共轭
[ ] 可循环时间演化
[ ] GPU 水平 IFFT
[ ] GPU 垂直 IFFT
[ ] FFT 数学参考测试通过
[ ] 垂直位移
[ ] 水平位移
[ ] 斜率
[ ] 水平导数
[ ] Jacobian
[ ] 动态泡沫
[ ] 泡沫帧率独立衰减
[ ] 四级联空间合成
[ ] Mipmap
[ ] 相机跟随海面
[ ] Tessellation
[ ] 距离衰减
[ ] Fresnel
[ ] Beckmann 高光
[ ] Smith 遮蔽
[ ] 环境反射
[ ] 波峰散射
[ ] 泡沫着色
[ ] 全部调试视图
[ ] 无 NaN/Inf
[ ] 无 OpenGL error
[ ] 无资源泄漏
[ ] 10 分钟稳定性测试通过
[ ] repeatTime 测试通过
[ ] fixed-seed 测试通过
```
