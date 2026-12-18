# 架构与实现细节

华为 Maleoon 910 原厂闭源用户态驱动（`libGFX_hisi.so.0.8.0` / `libhvgr.so`）最初面向旧版 Wayland/UKUI 环境构建。本项目不覆盖系统 Mesa 文件，也不依赖 `LD_LIBRARY_PATH` 劫持，而是通过 Linux 标准图形插件接口接入现代 Wayland 图形栈。

## 1. GLVND EGL Vendor ICD

- **源码与产物**：`src/maleoon_glvnd_egl.c` → `<libdir>/libEGL_maleoon910.so.0` + `/usr/share/glvnd/egl_vendor.d/10_maleoon910.json`
- **平台过滤与自动回落**：
  - 优先级排在 `50_mesa.json` 之前，但仅接管 `EGL_PLATFORM_WAYLAND_KHR` 与 Maleoon `EGL_PLATFORM_GBM_KHR`。
  - 对 X11 / XCB / Surfaceless、非 Maleoon DRM 设备以及 X Server 进程（`X` / `Xorg` / `Xwayland`）显式返回 `EGL_NO_DISPLAY`，无缝交由系统 Mesa（OpenGL 4.6）处理。
  - 拒绝桌面 OpenGL profile（`0x30FD`）及非 `EGL_OPENGL_ES_API` 上下文请求。
- **EGL 1.5 与扩展修复**：
  - `eglInitialize` 与 `eglQueryString(EGL_VERSION)` 对齐 EGL 1.5，并桥接全部 10 个 EGL 1.5 核心入口，保证 `libepoxy` 正确解析 `epoxy_eglWaitSync()`（修复 Linux 6.x+ 下 KWin 6 总览/拖边预览不可见及 `wp_linux_drm_syncobj_v1` 失败）。
  - 补齐 `EGL_EXT_device_query` / `EGL_EXT_device_enumeration`（上报 `/dev/dri/card0` 与 `/dev/dri/renderD128`）。
  - 修复 `libGFX_hisi` 的 `eglQueryDmaBufFormatsEXT` / `eglQueryDmaBufModifiersEXT`（回写 `*num_modifiers` 并为 RGB/RGBA 补齐 `DRM_FORMAT_MOD_LINEAR`）。
  - 在线适配系统原生 `libwayland-egl.so.1`（ABI v3 `wl_egl_window`）与 `hisi-dpu_gbm.so`。
- **渲染与着色器兼容**：
  - 导入 `XR24`（`DRM_FORMAT_XRGB8888`）DMA-BUF 纹理时强制 `GL_TEXTURE_SWIZZLE_A = GL_ONE`，避免未定义 alpha 字节导致 Plasma 任务栏缩略图经 `DropShadow` 预乘后过曝发白；复用为 `AR24` 时按上下文恢复 `GL_ALPHA`。
  - GLES2 / `#version 300 es` 着色器兼容修正：自动注入 `texture2D`、修正 `#if` 中未定义的 `GL_OES_standard_derivatives`、将滞后的 `#extension` 提升至 `#version` 之后并映射 `GL_OES_EGL_image_external_essl3`（修复 KWin 6.7+ 在严格 GLSL 编译器下回退软件渲染）。
  - `GL_VERSION` 附加点分驱动版本 `(Maleoon 0.8.0)`；补齐 `glGetGraphicsResetStatus{ARB,EXT,KHR}` 别名，修复 Qt6 `QRhiGles2` 误报 `Context is lost`。
- **DMA-BUF 同步与 `EGL_ANDROID_native_fence_sync`**：
  - 原厂 `/dev/hvgr0` 在 `glFlush()` 时不会给导入的 DMA-BUF 附加内核 `dma_resv` 围栏，且 Chromium / Electron 在缺少 `EGL_ANDROID_native_fence_sync` 时会跳过部分 UI 帧的 `glFlush()`。
  - 在 Linux 6.0+ 上通过 `DMA_BUF_IOCTL_EXPORT_SYNC_FILE` 自动探测，仅向客户端进程广播基于真实 `EGL_SYNC_FENCE_KHR` 与内核 `sync_file` 的 `EGL_ANDROID_native_fence_sync`，并结合按 FBO 追踪的 `glFlush -> glFinish` 与 `tls_finish_seq` 去重，根除 Chromium / Electron / VS Code 的局部闪烁。
  - 对 Wayland KMS 合成器进程自动跳过同步阻塞广播与中间 `glFlush -> glFinish` 升格，避免合成主线程停顿，同时保留客户端导入 fence 支持。

## 2. Mesa GBM 后端插件

- **源码与产物**：`src/maleoon_gbm_backend.c` → `<libdir>/gbm/hisi-dpu_gbm.so`
- 实现标准 Mesa GBM Backend ABI v1（`gbmint_get_backend`）。打开驱动名为 `hisi-dpu` 的 DRM 节点时由系统 `libgbm.so.1` 自动加载；对 X Server 进程返回 `NULL` 交回 Mesa。
- 关键修复：
  - 补齐 `DRM_FORMAT_MOD_INVALID` 回退、HEBC 双平面查询、`drmPrimeHandleToFD` 回退与 `gbm_surface` 前缓冲 `user_data` 跨帧持久化（兼容 KWin `DrmFramebuffer` 缓存）。
  - 保留调用方请求的规范 DRM fourcc（修复 `libGFX_hisi` 将 `AR24`/`XR24` 改写为 `AB24`/`XB24` 导致 PipeWire 录屏红蓝互换的问题）。
  - `gbm_bo_import(GBM_BO_IMPORT_FD_MODIFIER)` 在线性 `modifier == 0` 时自动回退 `GBM_BO_IMPORT_FD`，绕过 `libGFX_hisi` 拒绝 `modifier == 0` 导致的 Chromium / Electron Ozone Wayland 黑屏。

## 3. Wayland 零拷贝协议桥接

- **源码与产物**：`src/wl_bridge_{main,dmabuf,xdg}.c` → `<libdir>/maleoon910-gles/libmaleoon_wl_bridge.so`
- 客户端通过 `LD_PRELOAD` 加载，将 `libGFX_hisi` 发出的私有 `maleoon_buffer_sharing` (v5) 实时翻译为现代合成器（KWin 6）支持的标准 `zwp_linux_dmabuf_v1`（含华为 HEBC 32×4 双平面 modifier `0x0900000000000002`）。
- 其他兼容性处理：
  - 重定向 `drmOpen(NULL, "dpu_drm")` 至 `/dev/dri/renderD128`，绕过非 root `DRM_MASTER` 限制；兼容 `dlopen(..., RTLD_LOCAL)` 加载 Wayland 的插件（如 `fcitx5`）。
  - `wl_proxy` 延迟销毁引用计数与 LIFO `atexit()` 保护，根除 `libGFX_hisi` 析构在 `wl_display_disconnect()` 之后触发 UAF 崩溃（使原生 Firefox `gfxtest` 正常返回 0）。
  - `xdg_surface` 全周期 `ack_configure` 守卫（按 `(wl_display, wl_proxy_get_id)` 追踪，兼容 Qt6 `wl_proxy_create_wrapper`，覆盖全部 8 个 `wl_proxy_marshal*` 入口），防止 `plasmashell` 弹窗切换触发 `attached a buffer before configure event` 协议错误。

## 4. Flatpak GL 扩展

- **脚本与产物**：`scripts/sync-flatpak-gl.sh` → `runtime/org.freedesktop.Platform.GL.host/aarch64/1.4`
- 利用 Flatpak 内置的 `active-gl-driver = ["default", "host"]` 自动发现机制，无需设置 `FLATPAK_GL_DRIVERS`，所有 Freedesktop / GNOME / KDE Runtime 自动合并 `glvnd/egl_vendor.d`、`lib/gbm` 与 `vulkan/icd.d`。
- 插件内置宿主机路径 → `$ORIGIN` / `$ORIGIN/..` 双模式 `dlopen` 回退，同一份二进制同时服务宿主机和沙箱。
- **无需 `--device=all`**：`99-hvgr-maleoon.rules` 在 `devtmpfs` 下将 `/dev/dri/hvgr0` 硬链接至 `/dev/hvgr0`，配合桥接库对 `/dev/hvgr* → /dev/dri/hvgr*` 的透明回退，沙箱仅需标准 `--device=dri` 即可获得硬件加速，避免宿主磁盘与 USB 设备泄露进沙箱（同时解决 Flatpak 版 WPS 365 启动卡顿）。
- RPM `%posttrans` / `%filetriggerin`、DEB `postinst` / `triggers` 及 `maleoon910-flatpak-gl.service` 自动校验 6 个核心库指纹并在变更时刷新扩展。

## 5. KWin、虚拟键盘与 Xwayland 辅助

- **`KWIN_DRM_USE_MODIFIERS=0` 与 KWin ≤ 6.3 垫片**：解决 `hisi-dpu` 声明 `ADDFB2_MODIFIERS=1` 但平面 `IN_FORMATS` 仅含 0 个 modifier 导致的黑屏。KWin ≥ 6.4 直接依靠环境变量运行完整 Atomic Mode Setting 且保留 `cap_sys_nice+ep`；KWin ≤ 6.3（如 Debian 13 Plasma 6.3.6）因 `DrmPlane::init()` 忽略该变量，自动对 `kwin_wayland` 预加载 `libmaleoon_kwin_drm_shim.so`（仅拦截 `hisi`/`kirin` 节点的 `DRM_CAP_ADDFB2_MODIFIERS` 并在构造函数内从 `LD_PRELOAD` 剔除自身），升级至 KWin ≥ 6.4 后由触发器自动移除并恢复能力位。
- **5.10 内核动态提交裕量（`src/maleoon_kwin_margin.c`）**：systemd user environment generator（`< 1 ms` 启动），仅在原厂 Linux 5.10 `hisi-dpu` 内核上生效（Linux 6.x+ / `charlotte_dpu_drm` 自动跳过）。按 `clamp(0.36 × 帧周期, 3000, 6000) μs` 动态设置 `KWIN_DRM_OVERRIDE_SAFETY_MARGIN`（60Hz → `6000 μs`、75Hz → `4800 μs`、100Hz → `3600 μs`、120Hz+ → `3000 μs`），解决 KWin 6.4+ 在 5.10 上 60Hz 锁死 30 FPS 的问题。
- **`KWIN_COMPOSE=O2ES` / `KWIN_DISABLE_VULKAN=1`**：强制 KWin 合成器走 Maleoon GLES 3.2，不抢占 `/dev/dri/card0`（不影响客户端使用 Vulkan 1.2）。
- **`XWAYLAND_NO_GLAMOR=1`**：避免上游 `Xwayland` 因缺少华为 `glamor` 补丁导致 24-bit X11 窗口花屏。
- **`plasma-keyboard` 兼容**：在 KWin systemd drop-in 中前置 `PATH=/usr/libexec/maleoon910-bin:...`，避免保留 `cap_sys_nice+ep` 时 `AT_SECURE=1` 剥离 `LD_PRELOAD` 引发 `plasma-keyboard` 崩溃。

## 调试环境变量

| 变量 | 说明 |
| :--- | :--- |
| `MALEOON_WL_DEBUG=1` | 输出桥接库、GLVND 与 GBM 插件调试日志 |
| `MALEOON_NO_DMABUF_SYNC=1` | 关闭客户端 DMA-BUF FBO 隐式同步（用于排查同步开销） |
| `MALEOON_COMPOSITOR_NATIVE_FENCE=1` | 强制对 Wayland 合成器也广播 `EGL_ANDROID_native_fence_sync` |
| `__EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json` | 标准 GLVND 方式让单个应用切回系统 Mesa |
