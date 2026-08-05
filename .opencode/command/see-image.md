---
description: 分析用户最近粘贴的图片——自动搜索临时目录和微信缓存目录并调用 look_at 工具，无需用户手动保存文件
---

用户粘贴了图片，但当前模型（如 deepseek-v4-flash）不支持直接接收图片输入。
opencode 会把图片以本地路径形式挂在消息附件上（读取时报 "this model does not support image input"），
图片实际存在以下位置之一：
- 系统临时目录：%TEMP%（文件名形如 ScreenShot_YYYY-MM-DD_HHMMSS_xxx.png，剪贴板/截图渠道）
- 微信缓存目录：C:\Users\<用户名>\xwechat_files\*\temp\InputTemp\*.png（微信渠道）
- 或消息错误信息中直接给出的任意路径

你的任务：自动找到这些图片并用 look_at 工具分析，全程不要要求用户手动保存或提供路径。

执行步骤：

1. 首先检查本消息中是否包含图片路径报错信息（"Cannot read" 后跟的文件路径）——如果有，直接用这些路径作为候选，跳过搜索。

2. 没有路径则搜索（PowerShell）：
   Get-ChildItem -Path "$env:TEMP", "$env:LOCALAPPDATA\Temp", "$env:USERPROFILE\xwechat_files" -Recurse -ErrorAction SilentlyContinue | Where-Object { $_.Extension -match '\.(png|jpe?g|webp|gif|bmp)$' } | Sort-Object LastWriteTime -Descending | Select-Object -First 8 FullName, LastWriteTime, Length | Format-Table -AutoSize

3. 筛选候选：
   - 优先选取 LastWriteTime 与用户发消息时刻最接近的图片（一般就在最近几分钟内）。
   - 排除明显无关的文件（如 Installer.*.png 等安装包资源、程序图标等）。

4. 对每张候选图调用 look_at 工具，goal 写："详细描述这张图片的全部内容，包括所有可见文字、界面元素和图形细节"。
   - 若找到多张候选且用户可能想对比，逐张分析后给出对比结论。

5. 把 look_at 返回的文字描述综合后回复用户。

注意：
- 绝对不要要求用户手动保存图片或提供文件路径——除非穷尽搜索后确实找不到任何图片。
- 实在找不到时，如实告知：临时目录中的附件可能已被系统清理，此时才建议用户把图片保存到项目内路径（如 .omo/ref/）重试。
