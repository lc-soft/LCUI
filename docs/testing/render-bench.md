# CPU 渲染基准

`render-bench` 是独立的 xmake 目标，不在 `xmake test` 中运行，不引入图形依赖，也不以固定耗时作为通过条件。正常 Release 用于比较前后性能；带调试符号的 Release 用于定位热点；Debug 只用于排查正确性问题。

## 运行

```powershell
xmake f -m release -k static --render-bench-diag=n
xmake build render-bench
xmake run render-bench --mode=offscreen --scene=rounded --warmup=30 --frames=120
xmake run render-bench --mode=window --scene=text --damage=fragmented --warmup=30 --frames=120
xmake run render-bench --mode=window --scene=spinner --warmup=30 --frames=120
```

- `offscreen` 不创建原生窗口，支持 `solid`、`text`、`rounded`、`opacity`。复用同一 ARGB 画布，每帧整场绘制；输出 `update`、`clear`、`raster` 和 `total`。
- `window` 仅支持 Win32。静态场景支持 `none`、`small`、`fragmented` 和 `full`（默认）；`small` 和 `fragmented` 的输入总面积相同。`spinner` 固定步进角度，按部件实际行为产生脏区；不接受 `--damage`。`ui_server` 包括脏区与绘制，`present` 是调用侧 GDI 提交，不是屏幕出帧或 GPU 时间。
- `widgets` 是全部采样帧中 `ui_widget_render()` 返回值的总和：它是实际绘制次数，不是访问的节点数或去重后的数量。窗口初始化、消息泵、预热与帧校验均不计入样本。窗口采样时不要关闭、缩放或跨屏移动。

Win32 静态诊断构建：

```powershell
xmake f -m release -k static --render-bench-diag=y
xmake build render-bench
pwsh -NoProfile -File tests/benchmarks/check_render_bench.ps1 -Mode diagnostic
xmake run render-bench --mode=window --scene=text --damage=fragmented
```

诊断计数按采样区间累计，`diagnostic_mean_ms` 是每帧均值。`paint_pixels` 是所有实际绘制画布的面积之和，不去除重叠；`upload_bytes` 是传给 `SetBitmapBits` 的字节数，不代表驱动完成的传输。诊断有额外开销，不与正常 Release 的耗时混用。

## 首轮 Windows 基线

Intel Core Ultra 7 155H（16 核、22 线程），Windows 11 x64（26200），MSVC 2022 Release static。窗口可见，逻辑客户区 848×632，实测 1272×948 像素、144 DPI；离屏为 848×632 像素、96 DPI。每个场景同一配置独立运行三次，每次 30 帧预热、120 帧采样。下表单位 ms，各单元格为三次运行各自 p50、p95 的中位数，不将阶段分位数相加。

### 窗口模式（正常 Release）

| 场景 / 失效 | 动画推进 p50/p95 | 更新 p50/p95 | UI Server p50/p95 | 提交 p50/p95 | 整帧 p50/p95 |
|---|---:|---:|---:|---:|---:|
| 文字 / 无 | — | 0.027 / 0.057 | 0.004 / 0.011 | 0.936 / 8.214 | 0.976 / 8.240 |
| 文字 / 小块 | — | 0.033 / 0.059 | 0.036 / 0.073 | 0.932 / 9.237 | 1.015 / 9.294 |
| 文字 / 多块 | — | 0.031 / 0.067 | 0.049 / 0.093 | 0.967 / 7.971 | 1.067 / 8.039 |
| 色块 / 整窗 | — | 0.027 / 0.066 | 5.293 / 6.199 | 1.089 / 1.952 | 6.466 / 7.400 |
| 文字 / 整窗 | — | 0.032 / 0.064 | 6.957 / 7.737 | 1.091 / 2.013 | 8.239 / 9.191 |
| 圆角文字 / 整窗 | — | 0.034 / 0.070 | 15.030 / 16.462 | 0.980 / 1.667 | 16.277 / 17.408 |
| 圆角透明文字 / 整窗 | — | 0.034 / 0.058 | 15.348 / 17.029 | 0.924 / 1.523 | 16.362 / 18.098 |
| Spinner / 自然失效 | 0.018 / 0.054 | 0.033 / 0.061 | 136.626 / 154.257 | 1.065 / 1.997 | 137.813 / 156.030 |

### 离屏模式（正常 Release）

| 场景 | 更新 p50/p95 | 清屏 p50/p95 | 光栅化 p50/p95 | 整帧 p50/p95 |
|---|---:|---:|---:|---:|
| 色块 | 0.017 / 0.060 | 0.111 / 0.257 | 6.343 / 7.035 | 6.484 / 7.169 |
| 文字 | 0.020 / 0.042 | 0.133 / 0.257 | 8.478 / 9.351 | 8.620 / 9.578 |
| 圆角文字 | 0.024 / 0.058 | 0.163 / 0.312 | 10.836 / 11.951 | 11.055 / 12.162 |
| 圆角透明文字 | 0.024 / 0.063 | 0.158 / 0.273 | 10.873 / 11.829 | 11.085 / 12.010 |

离屏目标保留 alpha，PTK 窗口路径不保留目标 alpha，两者的像素尺寸也不同。不要用两张表的绝对值推导“窗口提交成本”。

### Win32 诊断（独立构建）

每个场景另外采样 120 帧，以下是每帧归一化的工作量与均值。所有场景都向 `SetBitmapBits` 提交 **4,823,424 字节/帧**，即使没有像素重绘。

| 场景 / 失效 | 输入矩形/帧 | 实绘矩形/帧 | 实绘像素/帧 | 整理 ms | 绘制 ms |
|---|---:|---:|---:|---:|---:|
| 文字 / 无 | 0 | 0 | 0 | 0.0042 | 0 |
| 文字 / 小块 | 1 | 1 | 2,304 | 0.0078 | 0.030 |
| 文字 / 多块 | 4 | 4 | 2,304 | 0.0072 | 0.041 |
| 色块 / 整窗 | 1 | 2 | 1,205,856 | 0.0039 | 4.663 |
| 文字 / 整窗 | 1 | 2 | 1,205,856 | 0.0041 | 6.151 |
| 圆角文字 / 整窗 | 1 | 2 | 1,205,856 | 0.0044 | 14.766 |
| 圆角透明文字 / 整窗 | 1 | 2 | 1,205,856 | 0.0046 | 16.167 |
| Spinner / 自然失效 | 202 | 219 | 813,600 | 0.0426 | 131.205 |

## CPU 优化优先级

1. **Spinner：先把旋转/下采样与重复走树分开测。** 主成本实测在 UI Server 绘制，不在调度角度、布局或呈现。`ui_spinner_on_paint()` 在失效时调用 [`ui_draw_rotate_into()`](../../src/widgets/draw_backend_software.c#L235)，然后呈现缓存；同时，UI Server 的 [`ui_server_render_rect()`](../../lib/ui-server/src/server.c) 对每个脏矩形从根调用 `ui_widget_render()`。实测同面积的 4 块比 1 块多做 4 倍 widget 绘制，说明碎片化确实放大了工作，但该对照只多约 0.013 ms，不能直接把 Spinner 的 137 ms 都归给碎片。下一轮分别测旋转/下采样内核，以及同动画状态下的脏区归并，保持画质并用像素对照验收。
2. **普通 UI：优先检查圆角离屏层，而不是先优化组透明度。** 同样的像素面积和 widget 绘制次数下，整窗圆角文字比普通文字多约 8.1 ms 的 UI Server p50；再加组透明度只多约 0.3 ms，落在数轮波动范围内。[`ui_renderer_create()`](../../lib/ui/src/ui_renderer.c#L245) 为圆角内容创建 ARGB 层，之后裁剪并混合；组透明度还有独立的合成路径。[`pd_canvas_create()`](../../lib/pandagl/src/canvas.c#L118) 会清零缓冲，[`pd_canvas_mix()`](../../lib/pandagl/src/canvas.c#L380) 处理像素混合。先量化离屏分配次数、清零字节和混合像素，再逐项试缓冲复用或跳过无意义的中间层；保留圆角裁剪和组透明度语义。当前实测定位到圆角场景的绘制路径，尚未用调用栈或逐操作计数拆出各函数占比。
3. **静态/小更新：Win32 固定拷贝单独处理。** 无失效时不绘制仍提交整窗；[`ptk_window_present()`](../../lib/ptk/src/windows/win32app.c) 的代码和上传字节计数一致。可先验证区分真正无失效与系统要求重绘，再比较保留现有 GDI 的局部拷贝。空闲/小更新的提交 p95 在本机波动大，未定位尾延迟原因；不把此项排在重绘与动效之前。

这些结果没有验证任何优化后的提速。Win32 关闭和改变尺寸时已检查会非零退出且不发布样本；没有验证跨屏 DPI 变化。POSIX 离屏路径不参与本次 Windows 基线，未完成运行验证。
