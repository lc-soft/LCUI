# LCUI 图像缩略图管线与缓存控制 设计文档

- 日期：2026-12-05
- 涉及仓库：`LCUI`（核心）、`kantu`（首个消费者）
- 状态：设计已确认，待评审后进入实施计划
- 相关文件：`lib/ui/src/ui_image.c`、`lib/ui/src/ui_widget_style.c`、`lib/ui/src/ui_widget.c`、`lib/pandagl/src/image/*`、`lib/pandagl/include/pandagl/image.h`

---

## 1. 背景

当前 LCUI 的图像系统只有“按路径缓存的全尺寸位图”，没有缩略图、没有缓存预算、也没有可见性感知的加载顺序。由此产生三类问题：

1. **内存不可控**
   - `ui_image_create()` 每次请求都按原图尺寸分配 canvas（`lib/ui/src/ui_image.c:229-230`）。
   - widget 的 `background-image` 在样式生效时立即 `ui_image_create()` 并持有引用（`lib/ui/src/ui_widget_style.c:543-546`）。
   - `ui_clear_images()` 只释放 `refs_count < 1` 的图（`lib/ui/src/ui_image.c:338-359`），离屏 widget 一直持有引用，解码内存永不回收。
2. **加载顺序与可见性无关**
   - `ui_image_create()` 每次把资源插到 `images` 链表头部并置 `changed = true`（`lib/ui/src/ui_image.c:142-143`）。
   - `ui_load_images()` 从头部开始解码，遇到 `changed` 就中断重来（`lib/ui/src/ui_image.c:285-300`）。
   - 结果是“最近请求优先”的 LIFO，不是“可见区域优先”；快速创建大量图像时会不断打断正在解码的图。
3. **没有缩略图**
   - film-view 这类 100×80 的 item 也会触发原图解码。
   - 没有 `background-size: 100% 100%` 等场景的尺寸适配策略。

kantu 的 film-view 已经暴露了这些问题：每 500ms 把新扫描到的文件一次性创建成 widget 并设置背景图，所有图片都会排队解码，且离屏图片不会释放。

---

## 2. 目标与非目标

### 2.1 目标

1. 引入 **source / variant** 两级图像模型，按目标尺寸解码并缓存。
2. 固定尺寸分桶，控制缓存基数与解码成本。
3. 解码时就缩小（JPEG scaled decode、PNG/BMP 逐行 box filter），避免“全尺寸解码后再缩”。
4. 缓存预算 + LRU + 可见性 pin/unpin + 离屏释放。
5. 可调度优先级的加载队列：可见 > 预取 > 离屏，支持时间片与抢占。
6. widget 延迟到布局后再请求，按实际 box 尺寸选择 variant。
7. 对 JPEG/WebP 提供低分辨率首 pass 预览（`UI_IMAGE_EVENT_PREVIEW`），由应用决定视觉呈现。
8. 保持现有 `background-image` 用法可用，平滑迁移。
9. 为未来 `<Image>` 部件预留清晰的命名与 API 空间。

### 2.2 非目标

- 不做“按行间隔填充”的渐进绘制（方案 A 已否决）。
- 不在本阶段实现动画 GIF/WebP 播放。
- 不在本阶段实现磁盘缩略图缓存。
- 不改变 CSS `background-position` / `background-repeat` 的绘制语义。
- 不把图像加载逻辑塞进每种 widget 的独立实现。

---

## 3. 术语

| 术语 | 含义 |
|---|---|
| source | 一个图像文件的元信息：路径、原始宽高、格式、文件大小、metadata 状态 |
| variant | 某个 source 在特定目标尺寸/DPI 下的解码结果 |
| bucket | 目标长边的固定档位 |
| full tier | 全尺寸缓存池（主图 / 显式 full 请求） |
| thumb tier | 缩略图缓存池（其余 bucket） |
| pin | 可见或显式固定的 variant，不参与淘汰 |
| request | widget 对某路径 + 目标尺寸 + fit 的请求 |
| preview | 低分辨率首 pass 产生的完整小图 |

---

## 4. 总体架构

```
widget (background-image / 未来 image 部件)
   │  记录 path + background-size + loading mode
   ▼
widget image request（布局后计算目标尺寸）
   │  ui_image_resource_request(path, req)
   ▼
image resource layer
   ├─ source cache: path → metadata + variants
   ├─ variant cache: (path, bucket, dpi) → decoded canvas
   ├─ priority queue
   └─ cache budget / LRU / pins
   │
   ▼
loader thread
   ├─ header probe
   ├─ preview pass（JPEG/WebP）
   ├─ target decode（pd_image_reader）
   └─ mutations → UI thread
   │
   ▼
ui_process_image_events()（UI 线程）
   └─ LOAD / ERROR / PROGRESS / PREVIEW
```

线程边界：

- UI 线程：样式、布局、可见性判断、pin/unpin、队列插入、事件派发、widget 操作。
- loader 线程：header 探测、解码、写 variant、追加 mutation。
- 任何 widget 操作都不得发生在 loader 线程。

---

## 5. 图像资源与变体

### 5.1 数据结构

```c
typedef enum {
        UI_IMAGE_VARIANT_THUMB,   /* 缩略图 / 小图 / 普通请求 */
        UI_IMAGE_VARIANT_FULL,    /* 主图 / 显式 full 请求 */
} ui_image_variant_kind_t;

typedef enum {
        UI_IMAGE_LOADING_AUTO,    /* 默认：按可见性 + 小图阈值 */
        UI_IMAGE_LOADING_EAGER,   /* 立即请求 */
        UI_IMAGE_LOADING_LAZY,    /* 严格等待可见 */
} ui_image_loading_t;

typedef enum {
        UI_IMAGE_META_UNKNOWN,
        UI_IMAGE_META_PROBING,
        UI_IMAGE_META_READY,
} ui_image_meta_state_t;

typedef struct {
        unsigned width;
        unsigned height;
        unsigned char *pixels;    /* RGBA，tightly packed */
        size_t size;
} ui_image_preview_t;

typedef struct {
        size_t full_bytes;
        size_t thumb_bytes;
        size_t full_limit;
        size_t thumb_limit;
        size_t full_count;
        size_t thumb_count;
        size_t hit_count;
        size_t miss_count;
        size_t evict_count;
} ui_image_cache_stats_t;

typedef struct {
        const char *path;
        int target_long;            /* 目标长边；桶值或原始长边 */
        uint8_t dpi_scale;          /* 1x / 1.25x / 1.5x / 2x */
        ui_image_variant_kind_t kind;
} ui_image_variant_key_t;

typedef struct ui_image_source {
        char *path;
        pd_image_header_t header;
        size_t file_size;
        ui_image_meta_state_t meta_state;
        ui_image_preview_t *preview; /* 可选，低分辨率首 pass */
        dict_t *variants;            /* key → variant */
        size_t refs;
        list_node_t lru_node;
} ui_image_source_t;

typedef struct ui_image_resource {
        ui_image_source_t *source;
        ui_image_variant_key_t key;
        pd_canvas_t data;
        ui_image_state_t state;      /* PENDING / LOADING / COMPLETE */
        pd_error_t error;
        float progress;
        unsigned refs;
        unsigned pins;
        list_t listeners;
        list_node_t queue_node;
        list_node_t lru_node;
} ui_image_resource_t;
```

说明：

- `fit` 只参与目标尺寸计算，不进入缓存 key；同一 `(path, target_long, dpi, kind)` 的位图与绘制方式无关。
- 只缓存原始比例的位图；`100% 100%` 在 paint 阶段拉伸。
- `UI_IMAGE_VARIANT_FULL` 用于主图/显式 full 请求；小图 eager 使用 `THUMB` + 原始长边，不桶化、不放大。
- preview 归属于 source（每个文件一份），通过 `ui_image_resource_get_preview()` 访问。

公开 API 头文件仍为 `lib/ui/include/ui/image.h`，内部实现拆为 `ui_image_resource.c` 与 `ui_image_loader.c`。

### 5.2 分桶

```c
static const uint16_t buckets[] = {
    16, 32, 64, 128, 256, 384, 512, 768, 1024, 1536, 2048, 2560
};
/* 主图/显式 full 请求不走桶表，按原始尺寸解码（kind=FULL） */
```

说明：

- `384` 用于填补 256→512 的 2× 跳变，避免 300px 左右目标浪费 2.8 倍面积。
- `FULL` 不是桶值，而是 `ui_image_variant_kind_t` 的一种：主图/显式 full 请求按原始尺寸解码。
- 普通缩略图目标超过 2560 时按 2560 封顶并记录日志。
- 目标小于 16 时使用 16，或直接使用源尺寸（取较小者）。
- 分桶作用于**长边**；短边由原始宽高比反推，保证位图比例不变。

### 5.3 目标尺寸计算

`background-size` 的映射：

| CSS 值 | 目标计算 | paint 行为 |
|---|---|---|
| `auto` / `none` | 原始尺寸（`target_long = 源长边`，kind=THUMB） | 按自然尺寸绘制 |
| `contain` | `scale = min(box_w/src_w, box_h/src_h)`，长边分桶 | 等比绘制，留白 |
| `cover` | `scale = max(box_w/src_w, box_h/src_h)`，长边分桶 | 等比绘制，裁剪 |
| 单值（`100%`、`200px`） | 宽度缩放，高度按原始比例 | 等比绘制 |
| 双值（`100% 100%`、`50% 200px`） | 按 **cover 规则**计算长边并分桶 | 按 CSS 框拉伸绘制 |

关键决策（已确认）：

- **只缓存原始比例的位图**；`100% 100%` 等拉伸场景取对应桶位图，由 paint 阶段临时拉伸。
- 双值场景用 cover 规则算目标，避免任一轴先解码成低分辨率再大幅放大。
- DPI：`box * dpi_scale` 后再分桶。
- 尺寸变化滞后：只有目标长边跨过桶边界才重新请求；窗口连续拉伸不触发重解码。
- `cover` 的中心裁剪优化留到二期（key 增加 `crop_aspect`）。

---

## 6. 解码管线

### 6.1 reader 注册表

把 `pd_image_reader` 从硬编码 PNG/JPEG 改为格式注册表：

```c
typedef struct pd_image_target {
        int width;
        int height;
        bool allow_upscale;   /* 默认 false；缩略图不允许放大 */
} pd_image_target_t;

typedef struct pd_image_reader_ops {
        const char *name;
        bool (*probe)(pd_file_reader_t *);
        pd_error_t (*read_header)(pd_image_reader_t *);
        pd_error_t (*start)(pd_image_reader_t *, const pd_image_target_t *);
        pd_error_t (*read_rows)(pd_image_reader_t *, int rows);
        void (*finish)(pd_image_reader_t *);
        void (*destroy)(pd_image_reader_t *);
} pd_image_reader_ops_t;

void pd_image_reader_register_ops(const pd_image_reader_ops_t *ops);
```

- `pd_image_reader_create_from_file()` 读 magic bytes 选择 ops。
- 每个格式一个编译开关：`with-png` / `with-jpeg` / `with-webp` / `with-gif` 等。
- `pd_image_reader_set_target_size(reader, w, h)` 在 `start` 前调用。

### 6.2 各格式实现

| 格式 | 目标尺寸解码 |
|---|---|
| JPEG | 在 `jpeg_start_decompress` 前设置 `scale_num/scale_denom`（1/1、1/2、1/4、1/8），再 box filter 到目标桶 |
| PNG | 逐行读取到行缓冲，按目标比例 box filter 写入目标 canvas，不分配原图尺寸 |
| BMP | 同 PNG |
| WebP | 使用 libwebp 的 scaled decode / 增量解码 |
| GIF | 先只支持首帧，逐行读取后 box filter |

**不使用 stb_image 作为核心解码器**：它只能整图解码，无法满足“解码时缩小”，且与现有 libjpeg/libpng 重复。stb 仅用于：

- 未来额外格式的 fallback（TGA/HDR 等）
- `stb_image_resize2` 作为重采样参考实现（不进入主链路）

### 6.3 安全限制

- 默认最大像素数：100 MP（可配置），超过直接拒绝，避免解压炸弹。
- 文件大小上限可配置。
- header 解析失败按 `ERROR` 处理并缓存错误状态，避免反复重试。

---

## 7. Widget 集成

### 7.1 延迟请求

`ui_widget_style.c` 不再在样式生效时立即 `ui_image_create()`，而是：

1. 解析 `background-image` 的 URL，保存 `path` + `fit` + `background-size`。
2. 标记 widget 的 image request 为 dirty。
3. 布局完成后（`ui_widget_resolve_background()` / layout pass）根据 box 计算目标尺寸并请求 variant。
4. 请求成功后订阅 LOAD/ERROR/PROGRESS/PREVIEW。
5. 样式变化、尺寸跨桶、销毁时释放旧资源。

新增显式 API：

```c
void ui_widget_set_background_image_url_sized(ui_widget_t *w,
                                              const char *path,
                                              int width, int height);
void ui_widget_set_image_loading(ui_widget_t *w, ui_image_loading_t mode);
void ui_widget_set_image_preview(ui_widget_t *w, bool enable);
```

`ui_widget_set_background_image_url()` 保持兼容，等价于“路径 + 从 CSS `background-size` 推导目标”。

### 7.2 小图 eager 阈值

规则（已确认）：

```
intrinsic_pixels <= 256 * 256  &&  file_size <= 128 KB
```

行为：

- 请求立即进入队列（不等可见性），按原始尺寸解码（kind=THUMB，不桶化、不放大）。
- 仍然异步解码，不阻塞 UI。
- 计入 thumb tier 预算。
- 离屏很远的小图仍可延迟探测；只有进入预取窗口后才读取 header。

### 7.3 header 探测

- `ui_image_resource_request()` 首次创建 source 时，metadata 状态为 `UNKNOWN`。
- loader 线程（或低优先级 probe 队列）执行 `stat` + `read_header`，结果写入 `ui_image_source`。
- 同一路径的后续请求直接命中 metadata，不重复开文件。
- 离屏超过预取窗口的请求不探测，避免 1000 个 film item 同时开文件。
- eager 判定在探测完成后进行。

### 7.4 可见性状态

每个带 image request 的 widget 由 UI 层维护状态：

```
VISIBLE   与视口相交
PREFETCH  视口外，预取窗口内
OFFSCREEN  更远
HIDDEN      display:none / visibility:hidden / 祖先不可见
```

- `VISIBLE`：请求立即提升到 P1，pin 当前 variant。
- `PREFETCH`：P2，按缩略图桶预取，不 pin。
- `OFFSCREEN`：P3；释放 variant 引用，只保留 request。
- `HIDDEN`：暂停请求，必要时释放 variant 引用。

预取窗口：视口向四周扩展 50%（可配置）。

---

## 8. 缓存控制

### 8.1 两级预算

```c
void ui_image_set_cache_limits(size_t full_bytes, size_t thumb_bytes);
void ui_image_get_cache_stats(ui_image_cache_stats_t *stats);
```

默认值：

- full tier：64 MB
- thumb tier：32 MB

`full tier` 只包含 `UI_IMAGE_VARIANT_FULL` 请求（主图/显式 full）；其余 variant（包括小图 eager 的原始尺寸 variant）属于 `thumb tier`。

### 8.2 计数

- `variant.bytes = width * height * bytes_per_pixel`
- 每个 tier 维护 `total_bytes` 与 LRU 链表。
- source 元信息不占大内存，单独计数。

### 8.3 淘汰

在 UI 线程的 `ui_clear_images()`（重命名为 `ui_image_cache_collect()`，保留旧名）中执行：

```
while (tier.total_bytes > tier.limit) {
        variant = lru_tail_unpinned(tier);
        if (!variant) break;          /* 全部被 pin，允许超预算并记录日志 */
        evict(variant);               /* 释放 canvas，保留 source metadata */
}
```

- 被 pin 的 variant 不淘汰。
- 离屏 widget 必须释放引用，否则无法淘汰。
- 淘汰后若仍有 request 存在，下次可见时重新入队解码。

### 8.4 pin 规则

- 可见 widget 的当前 variant：隐式 pin。
- 主图：`ui_image_resource_pin(resource, true)` 显式 pin。
- pin 计数归零后可被淘汰。

### 8.5 预览图

- preview 计入 thumb tier，尺寸很小（1/8 缩放）。
- 目标 variant 完成后，preview 在 source 仍有请求时保留；否则延迟释放。
- 预览图永不 pin。

---

## 9. 优先级调度

### 9.1 优先级

```c
typedef enum {
        UI_IMAGE_PRIORITY_PINNED = 0,
        UI_IMAGE_PRIORITY_VISIBLE,
        UI_IMAGE_PRIORITY_PREFETCH,
        UI_IMAGE_PRIORITY_BACKGROUND,
} ui_image_priority_t;
```

- `PINNED`：主图 / 显式 pin。
- `VISIBLE`：视口内；同优先级按到视口中心的距离排序。
- `PREFETCH`：预取窗口内。
- `BACKGROUND`：其余；等待时间超过 2s 时提升一级，避免饿死。

### 9.2 队列

- 用有序链表或最小堆维护 `(priority, enqueue_time, generation)`。
- 所有队列操作在 `ui_image_loader.mutex` 下进行。
- 新请求插入时若优先级高于当前解码项，设置 `preempt = true`。

### 9.3 时间片

```c
#define UI_IMAGE_DECODE_SLICE_MS 8
```

- loader 每次从队首取一个 variant，解码最多 8ms 或直到完成/被抢占。
- reader 已支持 `read_row_index`，可续读。
- 完成后追加 LOAD mutation，回到队首。
- 每次循环重新检查 generation，可见性变化或高优先级请求会抢占。

### 9.4 可见性重排

- UI 线程维护 `image_widgets` 列表（带 request 的 widget）。
- 滚动、resize、布局变化时把相关 widget 标记 dirty。
- 在 `ui_update()` 布局之后、绘制之前执行一次 `ui_image_update_visibility()`：
  - 对 dirty widget 调用 `ui_widget_in_viewport()`；
  - 更新 VISIBLE/PREFETCH/OFFSCREEN 状态；
  - pin/unpin、retain/release；
  - 必要时提升队列优先级并 bump generation。
- 避免每帧全量扫描：dirty 集合 + 视口变化时才重算。

### 9.5 线程模型

- 队列、pin、可见性只在 UI 线程修改。
- loader 线程只读队列/状态，写 variant 与 mutation。
- 所有事件在 `ui_process_image_events()` 中派发，禁止 loader 线程回调 widget。

---

## 10. 渐进预览

### 10.1 方案选择

- 采用 **B：低分辨率首 pass**。
- 不采用 A（输出行水位 + 临时填充），避免用户误判图像质量。
- 顺序逐行解码保留，progress 事件保留；应用自行决定加载中的视觉呈现（缩略图放大 + loading 提示）。

### 10.2 实现

对 JPEG/WebP：

1. 目标 bucket 长边 > 512 时，先以 `scale_denom=8` 解码一张完整小图。
2. 将小图存入 `source->preview`，追加 `UI_IMAGE_EVENT_PREVIEW`。
3. 再解码目标 variant。
4. 应用可通过 `ui_image_resource_get_preview()` 获取预览位图，自行放大绘制。

对 PNG/BMP：没有便宜的降采样首 pass，只发 progress；应用使用占位图/缩略图。

渐进式 JPEG/PNG 的多 pass 由 reader 自然产生 progress，不做额外填充。

### 10.3 事件

```c
UI_IMAGE_EVENT_PREVIEW   /* 新事件，携带 source 与 preview canvas */
```

widget 层可选订阅；`ui_widget_set_image_preview(w, true)` 时在资源未完成时绘制 preview（默认关闭，由应用决定）。

---

## 11. API 设计

### 11.1 资源层（重命名 + 兼容层）

公开类型与函数：

```c
typedef struct ui_image_resource ui_image_resource_t;

typedef struct {
        int width;
        int height;
        ui_image_fit_t fit;
        bool full;
} ui_image_request_t;

ui_image_resource_t *ui_image_resource_request(const char *path,
                                               const ui_image_request_t *req);
ui_image_resource_t *ui_image_resource_create(const char *path);
void ui_image_resource_retain(ui_image_resource_t *img);
void ui_image_resource_release(ui_image_resource_t *img);
bool ui_image_resource_valid(ui_image_resource_t *img);
bool ui_image_resource_pin(ui_image_resource_t *img, bool pinned);
const ui_image_preview_t *ui_image_resource_get_preview(ui_image_resource_t *img);

bool ui_image_resource_add_event_listener(ui_image_resource_t *img,
                                          ui_image_event_type_t type,
                                          ui_image_event_handler_t handler,
                                          void *data);
bool ui_image_resource_remove_event_listener(ui_image_resource_t *img,
                                             ui_image_event_type_t type,
                                             ui_image_event_handler_t handler,
                                             void *data);

/* inline 便捷函数，等价于 add/remove_event_listener */
bool ui_image_resource_on_load(ui_image_resource_t *img,
                               ui_image_event_handler_t handler, void *data);
bool ui_image_resource_on_error(ui_image_resource_t *img,
                                ui_image_event_handler_t handler, void *data);
bool ui_image_resource_on_progress(ui_image_resource_t *img,
                                   ui_image_event_handler_t handler, void *data);
bool ui_image_resource_on_preview(ui_image_resource_t *img,
                                  ui_image_event_handler_t handler, void *data);
bool ui_image_resource_off_load(ui_image_resource_t *img,
                                ui_image_event_handler_t handler, void *data);
bool ui_image_resource_off_error(ui_image_resource_t *img,
                                 ui_image_event_handler_t handler, void *data);
bool ui_image_resource_off_progress(ui_image_resource_t *img,
                                    ui_image_event_handler_t handler,
                                    void *data);
```

说明：

- `ui_image_request_t.width/height` 是布局给出的目标框尺寸；`fit` 决定用 contain/cover/拉伸规则计算目标长边。
- `width <= 0 || height <= 0` 表示按自然尺寸（`auto`）。
- `full = true` 时忽略桶表，按原始尺寸解码并归入 full tier。

事件类型：

```c
typedef enum {
        UI_IMAGE_EVENT_LOAD,
        UI_IMAGE_EVENT_ERROR,
        UI_IMAGE_EVENT_PROGRESS,
        UI_IMAGE_EVENT_PREVIEW,
} ui_image_event_type_t;
```

兼容层（`ui/image.h` 尾部）：

```c
typedef ui_image_resource_t ui_image_t;
#define ui_image_create ui_image_resource_create
#define ui_image_destroy ui_image_resource_release
#define ui_image_valid ui_image_resource_valid
#define ui_image_on_load ui_image_resource_on_load
#define ui_image_on_error ui_image_resource_on_error
#define ui_image_on_progress ui_image_resource_on_progress
#define ui_image_on_preview ui_image_resource_on_preview
#define ui_image_off_load ui_image_resource_off_load
#define ui_image_off_error ui_image_resource_off_error
#define ui_image_off_progress ui_image_resource_off_progress
#define ui_image_add_event_listener ui_image_resource_add_event_listener
#define ui_image_remove_event_listener ui_image_resource_remove_event_listener
```

说明：

- `ui_get_image(path)` 保留，返回 FULL variant。
- `ui_load_images()` / `ui_process_image_events()` / `ui_clear_images()` 作为 loader 引擎函数保留名称。
- 新代码使用 `ui_image_resource_*`；旧代码通过宏继续编译。
- 迁移统计：LCUI 内部约 101 处 `ui_image_*`，kantu 约 30 处；兼容层保证可分阶段替换。

### 11.2 Widget 层（二期）

部件命名（已确认）：

- prototype：`"image"`
- C API：`ui_create_image()`、`ui_register_image()`、`ui_image_set_source()`、`ui_image_set_fit()`、`ui_image_set_loading()`、`ui_image_set_preview()`
- TS：`<Image>`

注意：

- 资源层已改名为 `ui_image_resource_*`，`ui_image_*` 前缀留给部件。
- 不使用 `ui_image_on_load()` 作为 widget API，避免与旧资源宏冲突；widget 事件通过 `ui_widget_on(w, "load", ...)`。
- 应用层如同时使用 `@lcui/fluent-icons` 的 `Image`，可自行 `import { Image as ImageIcon }`，不作为库层约束。
- 不使用 `image_view` 作为 prototype 名，避免与 kantu 的 `image_view` 组件冲突。

### 11.3 TS 用法（二期）

```tsx
import { Image } from "@lcui/react";

<Image
  src="./photo.jpg"
  fit="contain"
  loading="lazy"
  className="thumb"
/>
```

---

## 12. 线程与状态机

### 12.1 source 元信息

```
UNKNOWN → PROBING → READY
                  ↘ ERROR
```

### 12.2 variant

```
QUEUED → DECODING → COMPLETE
   ↑         │
   └─────────┘  （被抢占/可见性变化）
        ↘ ERROR
        ↘ EVICTED（从缓存移除）
```

### 12.3 widget request

```
NONE → PENDING → READY
        ↓
      ERROR
```

### 12.4 可见性

```
VISIBLE ↔ PREFETCH ↔ OFFSCREEN
   ↕
 HIDDEN
```

所有状态迁移在 UI 线程完成；loader 线程只修改 variant 的 `state/progress` 并追加 mutation。

---

## 13. 文件级改动清单

### 13.1 pandagl

- `lib/pandagl/include/pandagl/image.h`
  - `pd_image_reader_ops_t`、`pd_image_target_t`
  - `pd_image_reader_register_ops()`、`pd_image_reader_set_target_size()`
- `lib/pandagl/src/image/reader.c`
  - 格式探测、ops 分发
- `lib/pandagl/src/image/jpeg.c`
  - `scale_num/scale_denom` 支持
- `lib/pandagl/src/image/png.c` / `bmp.c`
  - 逐行 box filter 到目标 canvas
- 新增可选 reader：`webp.c`、`gif.c`

### 13.2 UI 资源层

- `lib/ui/include/ui/image.h`
  - 新资源 API + 兼容宏
- `lib/ui/src/ui_image.c`
  - 拆分为 `ui_image_resource.c`（source/variant/cache）与 `ui_image_loader.c`（队列/线程/事件）
- `lib/ui/src/ui_image_cache.c`（可选）
  - 预算、LRU、统计

### 13.3 Widget 集成

- `lib/ui/src/ui_widget_style.c`
  - 延迟请求、目标尺寸计算
- `lib/ui/src/ui_widget.c`
  - widget image request 状态、visibility dirty
- `lib/ui/src/ui_scrollarea.c`（或对应实现）
  - 滚动偏移变化时标记 visibility dirty
- `lib/ui/src/ui_updater.c`
  - 在 update 阶段调用 `ui_image_update_visibility()`

### 13.4 二期部件

- `lib/ui/include/LCUI/widgets/image.h`
- `lib/ui/src/widgets/image.c`
- `packages/react` 增加 `<Image>` wrapper

### 13.5 构建

- `lib/pandagl/xmake.lua`
  - `option("with-webp")` / `option("with-gif")`

---

## 14. 测试与验收

### 14.1 单元测试

- 分桶函数：16/256/384/512/2560/FULL 边界
- 目标尺寸计算：auto/contain/cover/单值/双值/DPI
- 缓存：预算、LRU、pin、离屏释放、零引用回收
- 优先级：可见 > 预取 > 离屏；抢占；aging
- refcount：retain/release/pin 的平衡
- 线程安全：并发请求 + 可见性变化（可用 stress test）

### 14.2 集成测试

- kantu film-view：1000 张图，滚动、内存峰值、加载顺序
- 主图：FULL variant、pin、缩放/平移
- `background-size: 100% 100%`：取桶位图后拉伸，无失真
- 窗口 resize：只跨桶时重解码
- DPI 1x/1.5x/2x
- JPEG/PNG/BMP；WebP/GIF（可选开关）

### 14.3 验收标准

- 1000 张缩略图场景下，thumb tier 不超过配置预算
- 可见 item 优先于离屏 item 完成解码
- 滚动时首屏可见图片在 100ms 内获得 preview 或完整图（本地 SSD）
- UI 线程无文件 IO、无解码
- 旧 API 编译通过，行为兼容
- 无跨线程 widget 操作

### 14.4 基准

- 单张 4K JPEG 全尺寸/1/8/目标桶解码耗时
- 1000 张缩略图的内存峰值与加载总时长
- 缓存命中率（滚动往返）

---

## 15. 分阶段实施

### 阶段 1：核心管线

1. resource/variant 模型 + 分桶 + 目标尺寸计算
2. `pd_image_reader` 注册表 + JPEG scale + PNG/BMP box filter
3. 延迟请求 + 小图 eager + header 探测
4. 缓存预算/LRU/pin/离屏释放
5. 优先级队列 + 时间片 + 可见性重排
6. `background-image` 接入；kantu 验证

### 阶段 2：image 部件与预览

1. `<Image>` 部件（prototype `"image"`）
2. preview 事件 + 可选 preview 绘制
3. cover 裁剪优化
4. WebP/GIF reader（可选开关）

### 阶段 3：增强（可选）

1. 磁盘缩略图缓存
2. 多 worker 解码
3. 动画图像

---

## 16. 风险与开放问题

### 16.1 风险

- PNG 逐行 box filter 需要改动 reader 的行读取路径，否则峰值内存仍是原图。
- 可见性扫描如果全量执行会卡；必须使用 dirty 集合。
- 离屏释放/重新请求需要严格配平，否则缓存只增不减或悬空。
- 预览 pass 会增加一次解码；只对目标较大的 JPEG/WebP 启用。
- 分桶 2560 封顶对 4K/8K 全屏主图不够，必须配合 FULL。

### 16.2 已解决的设计问题

- 宽高比：只缓存原始比例位图；拉伸在 paint 阶段完成；双值用 cover 规则算目标。
- stb：不作为核心解码器。
- 渐进显示：只做低分辨率首 pass，不做行填充。
- 命名：资源 `ui_image_resource_*`；部件 `image`（二期）。
- 小图阈值：256×256 + 128 KB；header 异步探测。

### 16.3 待评审确认的默认值

- full 64 MB / thumb 32 MB
- 预取窗口：视口外扩 50%
- 时间片 8 ms
- 预览阈值：目标长边 > 512
- 最大像素 100 MP

---

## 17. 兼容性

- `ui_image_t` / `ui_image_create` 等通过 typedef + 宏继续可用。
- `ui_widget_set_background_image_url` 行为保持，内部改为延迟请求。
- `ui_get_image` 返回 FULL variant。
- 现有事件/回调签名不变；新增 PREVIEW 事件。
- 目标：阶段 1 不要求 kantu 修改即可编译运行；阶段 2 再迁移到 `<Image>`。
