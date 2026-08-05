---
name: math-compute
description: 当任务涉及任何数学计算、数值推导或符号运算时，必须使用本 skill 通过 Python（numpy/sympy/scipy）实际计算，禁止仅凭内部推理给出数值结果。适用场景包括但不限于：矩阵运算（求逆、行列式、特征值、SVD）、四元数（slerp、欧拉角互转、绕轴旋转）、向量几何（叉积、点积、归一化、投影）、微积分（求导、积分、极限、级数）、符号推导与恒等式化简、线性方程组、曲线曲面（贝塞尔、样条、插值）、坐标变换（模型/视图/投影矩阵）、光照与渲染公式、几何求交、数值稳定性分析、统计计算。触发词：算一下、计算、推导、化简、矩阵、四元数、求逆、行列式、特征值、求导、积分、solve、inverse、determinant、贝塞尔、投影矩阵、叉积、点积。
---

# 数学计算规范（图形学/渲染向）

## 硬性规则

1. **任何具体数值或符号计算，必须先写 Python 代码并执行，拿到真实输出后再组织回答。** 禁止凭推理/心算给出数值或符号结果——这正是本 skill 存在的意义。
2. 数值计算用 **numpy**；符号推导、化简、恒等式、求导积分用 **sympy**；高级数值（数值积分、优化、插值、特殊函数）用 **scipy**。
3. 动手前先明确符号约定并在代码注释中写明：坐标系（左手/右手）、矩阵存储（行主/列主）、深度方向（-z 还是 +z）、角度单位（弧度/度）。**符号约定错误是最常见的坑，推导前必须显式声明。**
4. 结果必须交叉验证：
   - 矩阵求逆 → 验证 `M @ M_inv ≈ I`（打印误差范数）
   - 符号结果 → `sp.simplify()` / `sp.trigsimp()` 化简后再展示
   - 解析解 → 用数值代入交叉验证
   - 浮点结果 → `np.round()` 控制精度，避免长尾噪声

## 调用方式（Windows 环境）

- Python 3.11 已装：numpy 2.4、sympy 1.14、scipy 1.17（不需要装任何东西）
- **优先写临时脚本文件执行**（避免 `python -c` 的引号转义问题）：
  1. 脚本写到 `C:\Users\Administrator\AppData\Local\Temp\opencode\` 下（如 `math_calc.py`）
  2. 执行 `python <脚本路径>`
- 短小表达式可用 `python -c "..."`，但注意 PowerShell 双引号内 `$` 需转义或改用单引号

## 常用代码模板

### 矩阵运算（numpy）
```python
import numpy as np
np.set_printoptions(precision=6, suppress=True)
M = np.array([[0.866, -0.5, 0.0, 1.5],
              [0.5,   0.866, 0.0, 2.0],
              [0.0,   0.0,   1.0, 0.0],
              [0.0,   0.0,   0.0, 1.0]])
Minv = np.linalg.inv(M)
print('M@Minv 误差:', np.linalg.norm(M @ Minv - np.eye(4)))  # 验证
```

### 符号推导（sympy）
```python
import sympy as sp
x, y, z, f, n = sp.symbols('x y z f n')
P = sp.Matrix([[f, 0, 0, 0], [0, f, 0, 0],
               [0, 0, f+n, -f*n], [0, 0, 1, 0]])
clip = P * sp.Matrix([x, y, z, 1])
print(sp.simplify(clip))
```

### 四元数（numpy，wxyz 顺序）
```python
import numpy as np
def quat_mul(a, b):  # a,b = [w,x,y,z]
    w1,x1,y1,z1 = a; w2,x2,y2,z2 = b
    return np.array([w1*w2 - x1*x2 - y1*y2 - z1*z2,
                     w1*x2 + x1*w2 + y1*z2 - z1*y2,
                     w1*y2 - x1*z2 + y1*w2 + z1*x2,
                     w1*z2 + x1*y2 - y1*x2 + z1*w2])
def quat_slerp(a, b, t):
    a, b = a/np.linalg.norm(a), b/np.linalg.norm(b)
    dot = np.clip(np.dot(a, b), -1, 1)
    if dot < 0: b, dot = -b, -dot
    th = np.arccos(dot)
    if th < 1e-8: return a
    return (np.sin((1-t)*th)*a + np.sin(t*th)*b) / np.sin(th)
```

### 贝塞尔曲线（数值）
```python
import numpy as np
def bezier(p, t):  # p: (n+1, dim) 控制点
    n = len(p) - 1
    return sum(np.math.comb(n, i) * (1-t)**(n-i) * t**i * p[i] for i in range(n+1))
def bezier_dt(p, t):  # 一阶导
    n = len(p) - 1
    return n * sum(np.math.comb(n-1, i) * (1-t)**(n-1-i) * t**i * (p[i+1]-p[i]) for i in range(n))
```

## 汇报格式

回答中包含计算结果时，附上关键代码片段或说明"已用 Python 实际计算验证"，让用户知道结果来自工具而非推理。若结果与直觉/常见公式不符，优先怀疑**符号约定**（坐标系、矩阵顺序、角度单位），检查后重算，而不是强行圆场。
