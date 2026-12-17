# maleoon910-wayland-compat

适用于 **麒麟 9000C（Maleoon 910 GPU + `hisi-dpu` DRM）** 的开源原生 **GLVND EGL Vendor ICD**、**Mesa GBM 后端插件**、**零拷贝 Wayland 协议桥接层** 与 **标准 Flatpak GL 扩展**，让现代 Linux 发行版（如 Fedora 42–45、Debian、Ubuntu、Arch Linux ARM）上的 **KDE Plasma 6 (Wayland)**、**Plasma Login Manager**、**Qt6 / QtWebEngine**、**GTK4**、**原生未修改 Firefox** 与 **Flatpak 沙箱应用** 全部开箱使用 Maleoon 910 硬件加速，**全程零 `LD_LIBRARY_PATH` 覆盖、不覆盖系统任何 Mesa / GLVND 文件、不修改任何应用启动脚本，也不剥离 `kwin_wayland` 的 `cap_sys_nice` 实时调度能力位**。

> **免责声明 / Legal Notice**
> - 本项目为非官方独立开源互操作兼容层（MIT License），与华为技术有限公司及麒麟软件有限公司无任何关联。
> - **本仓库不包含任何华为或麒麟专有闭源驱动、编译器或固件二进制文件。**
> - 用户需使用本项目提供的 `scripts/extract-blobs.sh`，从自己合法拥有的擎云电脑原厂预装系统（Kylin V10 / UOS）中本地提取所需的闭源库与固件。
>
> **配套开源生态项目**：
> - **Fedora TuneD CPU 调频方案**：[kirin9000c-fedora-tuning](https://github.com/meanlint/kirin9000c-fedora-tuning)（提供预打包通用 `noarch` RPM，修复 Fedora 默认 `tuned` 将麒麟 9000C 降频至 418 MHz 导致卡顿的问题，适用于希望保留 `tuned` / 电源模式切换的笔记本或桌面用户；**台式机无电池用户更好的选择是直接停用或卸载 `tuned` / `tuned-ppd`**，原厂内核本身即默认满频 `performance` + 原生 `cpuidle`）。
> - **全发行版声卡音频路由修复**：[kirin9000c-linux-audio](https://github.com/charlotte-linux/kirin9000c-linux-audio)（提供通用 `noarch` RPM / `_all.deb` / 通用脚本，原生接入 PipeWire ACP 与 PulseAudio，解决麒麟 9000C 声卡 DMA 卡死导致视频卡在第一帧及耳机/HDMI/DP 热插拔路由问题）。

---

## 工作原理（v1.3.7 原生插件 + Flatpak GL 扩展架构）

华为 Maleoon 910 的原厂闭源用户态驱动（`libGFX_hisi.so.0.8.0` / `libhvgr.so`）最初面向旧版 Wayland/UKUI 环境构建。本项目彻底放弃了容易与 Mesa/GLX 冲突的 `LD_LIBRARY_PATH` 覆盖，改用 Linux 标准图形插件接口与标准 Flatpak GL 扩展无缝接入系统图形栈：

1. **原生 GLVND EGL Vendor ICD（`src/maleoon_glvnd_egl.c` → `<libdir>/libEGL_maleoon910.so.0` + `/usr/share/glvnd/egl_vendor.d/10_maleoon910.json`）**
   - 直接接入系统 `libglvnd`（原生 `libEGL.so.1`、`libGLESv2.so.2`、`libGL.so.1`、`libGLdispatch.so.0`），优先级排在 `50_mesa.json` 之前。
   - 仅接管 **Wayland (`EGL_PLATFORM_WAYLAND_KHR`)** 与 **Maleoon GBM (`EGL_PLATFORM_GBM_KHR`)** 平台，对 **X11 / XCB / Surfaceless / 非 Maleoon 设备** 以及 **X Server 进程（`X` / `Xorg` / `Xwayland` 等）** 显式返回 `EGL_NO_DISPLAY`，自动无缝回落至系统 Mesa（`50_mesa.json` / `libGLX_mesa.so.0` OpenGL 4.6），防止上游 Xorg `modesetting` + `glamor` 因缺少华为私有补丁而崩溃（修复 Debian/Ubuntu/Arch 等默认 X11 版 SDDM/LightDM/GDM 无法启动图形界面问题）。
   - 在线透明适配系统原生 `libwayland-egl.so.1`（ABI v3 `wl_egl_window`）与下文 `hisi-dpu_gbm.so` 的 GBM 句柄，无需替换 `libwayland-egl.so.1`。
   - 完整对齐 **EGL 1.5** 版本上报（`eglInitialize` 与 `eglQueryString(EGL_VERSION)` 均对齐 1.5 并桥接全部 10 个 EGL 1.5 核心入口，使 `libepoxy` 正确解析 `epoxy_eglWaitSync()`，修复 Linux 6.x+ 下 KWin 6 总览/拖边最大化预览隐形与客户端 `wp_linux_drm_syncobj_v1` 显式同步失败）、`EGL_EXT_device_query` / `EGL_EXT_device_enumeration`（上报 `/dev/dri/card0` 与 `/dev/dri/renderD128`）、修复 `libGFX_hisi` 的 `eglQueryDmaBufFormatsEXT` / `eglQueryDmaBufModifiersEXT` 缺陷（回写 `*num_modifiers` 并为 RGB/RGBA 格式补齐 `DRM_FORMAT_MOD_LINEAR` `0x0`）、`XR24`（`DRM_FORMAT_XRGB8888`）DMA-BUF 纹理自动强制 `GL_TEXTURE_SWIZZLE_A = GL_ONE`（修复 `libGFX_hisi` 将无透明通道 `XR24` 的未定义字节采样为 `A = 0` 导致 Plasma 任务栏缩略图经 `DropShadow` 预乘叠加后过曝发白且丢失阴影的问题，纹理复用为 `AR24` 时按上下文自动恢复 `GL_ALPHA`）、GLES2 扩展与 `#version 300 es` 着色器兼容修正（自动注入 `texture2D`、将 `#if` 中未定义的 `GL_OES_standard_derivatives` 转为 `defined(...)`、并将 `precision` 之后的滞后 `#extension` 提升至 `#version` 后并映射 `GL_OES_EGL_image_external_essl3`，修复 KWin 6.7.x / Debian Testing 在严格 GLSL 编译器下退回软件渲染的问题）、`GL_VERSION` 点分驱动版本后缀 `(Maleoon 0.8.0)`、aarch64 下 `glGetGraphicsResetStatus{ARB,EXT,KHR}` 别名（修复 Qt6 `QRhiGles2` 误报 `Context is lost`），以及 **精准 DMA-BUF FBO 隐式同步 + Linux 6.0+ `EGL_ANDROID_native_fence_sync` 内核 `sync_file` 仿真**（因原厂 `/dev/hvgr0` 在 `glFlush()` 时不会往导入的 DMA-BUF 挂载内核 `dma_resv` 围栏，且现代 Chromium / Electron 在缺少 `EGL_ANDROID_native_fence_sync` 时会在单上下文 UI 帧中跳过 `glFlush()`；在 Linux 6.0+ 内核上通过 `DMA_BUF_IOCTL_EXPORT_SYNC_FILE` 自动探测并仅向客户端进程广播基于真实 `libGFX_hisi` `EGL_SYNC_FENCE_KHR` 与内核 `anon_inode:sync_file` 的 `EGL_ANDROID_native_fence_sync` 同步，配合按 FBO 追踪的 `glFlush -> glFinish`、`eglMakeCurrent` 上下文 FBO 状态恢复与 `tls_finish_seq` 去重，彻底根除 Chromium / Electron / Antigravity / VS Code 在 5.10 与 6.18 内核下的局部界面闪烁，无需手动追加 `--ui-disable-partial-swap`；对 Wayland KMS 合成器进程则自动跳过同步阻塞的扩展广播与中间 `glFlush -> glFinish` 升格以避免主线程反复停顿，同时无条件保留客户端导入 fence 支持，支持 `MALEOON_NO_DMABUF_SYNC=1` / `MALEOON_COMPOSITOR_NATIVE_FENCE=1` 调试开关）。
   - 严格拒绝桌面 OpenGL profile（`EGL_CONTEXT_OPENGL_PROFILE_MASK = 0x30FD`）与非 `EGL_OPENGL_ES_API` 上下文请求。
2. **原生 Mesa GBM 后端插件（`src/maleoon_gbm_backend.c` → `<libdir>/gbm/hisi-dpu_gbm.so`）**
   - 实现标准版本化 Mesa GBM Backend ABI v1（`gbmint_get_backend`，与 NVIDIA `nvidia-drm_gbm.so` 相同机制）。
   - 当任意非 X Server 进程（`kwin_wayland`、`Plasma Login`、`QtWebEngine` / Chromium / Electron、`xdg-desktop-portal`）通过系统原生 `libgbm.so.1` 打开内核驱动名为 `hisi-dpu` 的 DRM 节点时，系统 `libgbm.so.1` 自动加载 `hisi-dpu_gbm.so`；对 X Server 进程（`Xorg` / `Xwayland` 等）主动返回 `NULL` 交回 Mesa。
   - 补齐 `DRM_FORMAT_MOD_INVALID` 回退、HEBC 2-plane 平面数查询、`drmPrimeHandleToFD` 回退、`gbm_surface` 前缓冲 `user_data` 跨帧持久化（兼容 KWin `DrmFramebuffer` 缓存）、保留调用方请求的规范 DRM fourcc（修复 `libGFX_hisi` `gbm_bo_create_with_modifiers()` 将 `AR24`/`XR24` 篡改为 `AB24`/`XB24` 导致 KWin PipeWire ScreenCast 红蓝互换且第 4 字节清零的缺陷），以及 `gbm_bo_import(GBM_BO_IMPORT_FD_MODIFIER)` 对线性 `modifier == 0` 缓冲自动回退 `GBM_BO_IMPORT_FD`（绕过 `libGFX_hisi` 拒绝 `modifier is 0` 导致 Chromium / Electron Ozone Wayland 应用黑屏无画面的缺陷）。
   - 彻底消除 QtWebEngine / Chromium `NativePixmap` 分配失败崩溃，**不再需要 `QTWEBENGINE_CHROMIUM_FLAGS=--disable-gpu-compositing`**。
3. **私有 Wayland 缓冲协议零拷贝桥接（`src/wl_bridge_{main,dmabuf,xdg}.c` → `<libdir>/maleoon910-gles/libmaleoon_wl_bridge.so`）**
   - 因现代合成器（KWin 6）移除了旧版 `wl_drm`，客户端仍需通过 `LD_PRELOAD` 加载该桥接库，将 `libGFX_hisi` 发出的私有 `maleoon_buffer_sharing` (v5) 协议实时翻译为标准 `zwp_linux_dmabuf_v1`（含华为 HEBC 32×4 双平面 modifier `0x0900000000000002` 布局还原），实现客户端到合成器零拷贝提交。
   - 重定向 `drmOpen(NULL, "dpu_drm")` 至 `/dev/dri/renderD128` 绕过非 root `DRM_MASTER` 认证限制；兼容 `dlopen(..., RTLD_LOCAL)` 加载 Wayland 的插件程序（如 `fcitx5`）。
   - 内置 `wl_proxy` 延迟销毁引用计数、LIFO `atexit()` 退出期保护（根除 `libGFX_hisi` 析构函数在 `wl_display_disconnect()` 之后触发 UAF 段错误，使原生 Firefox `gfxtest` 正常返回 0 并开箱启用硬件 WebRender + WebGL 1/2），以及 **`xdg_surface` 全周期 `ack_configure` 守卫**（按 `(wl_display, wl_proxy_get_id)` 追踪以兼容 Qt 6 `wl_proxy_create_wrapper`，覆盖全部 8 个 `wl_proxy_marshal*` 入口，仅在 `ack_configure` 置位并兼容 `attach(NULL)+commit` 解映射复位与残留缓冲清理，在原自定义队列或默认队列上安全回收被拦截的 `wl_buffer`，根除 `plasmashell` 弹窗/通知切换触发 `xdg_surface: error 3: attached a buffer before configure event` 闪退）。
4. **类 NVIDIA 标准 Flatpak GL 扩展（`scripts/sync-flatpak-gl.sh` → `runtime/org.freedesktop.Platform.GL.host/aarch64/1.4`）**
   - 利用上游 Flatpak 内置的 `active-gl-driver = ["default", "host"]` 自动发现机制，本地就地打包并安装标准扩展 `org.freedesktop.Platform.GL.host//1.4`，**无需设置 `FLATPAK_GL_DRIVERS`**，所有 Freedesktop / GNOME / KDE Runtime 自动合并 `glvnd/egl_vendor.d`、`lib/gbm` 与 `vulkan/icd.d`。
   - `libEGL_maleoon910.so.0` 与 `hisi-dpu_gbm.so` 内置宿主机绝对路径 → `$ORIGIN` / `$ORIGIN/..` soname 双模式 `dlopen` 回退，同一份插件二进制同时服务宿主机与 Flatpak 沙箱。
   - **零 `--device=all` 安全透传**：通过 `99-hvgr-maleoon.rules` 在同属 `devtmpfs` 的 `/dev/dri/hvgr0` 建立指向 `/dev/hvgr0` 的同 inode 硬链接，配合 `libmaleoon_wl_bridge.so` 对 `/dev/hvgr* → /dev/dri/hvgr*` 的透明回退，Flatpak 应用只需标准 `--device=dri` 即可使用 Maleoon 910 硬件加速，**不再需要全局 `--device=all`**（完整保留设备沙盒隔离，避免宿主 `/dev/disk/by-uuid`、硬盘、USB 等设备泄露进沙盒，也根除了 Flatpak 版 WPS 365 因读取 `zram0` 随机 UUID 导致每次重启后启动卡顿十几秒的问题）。
   - RPM `%posttrans` / `%filetriggerin`、DEB `postinst` / `triggers` 与 systemd 开机服务（`maleoon910-flatpak-gl.service`，每次开机轻量核对 6 个核心库指纹并在驱动变更时自动刷新）共同维护扩展生命周期；默认开启系统级 `flatpak override --system`（仅注入沙箱内 `libmaleoon_wl_bridge.so`，升级时自动清理旧版残留的全局 `devices=all;`）以便桌面应用开箱即用，也支持 `--no-global-override` / `--app <app-id>` 按应用精准注入（注：全局模式下极少数不挂载 GL 扩展的纯 CLI Flatpak Runtime 会由 `ld.so` 打印一条无害的预加载告警）。
5. **KWin / `hisi-dpu` / 虚拟键盘 / Xwayland 最小化配置（`config/`）**
   - **`KWIN_DRM_USE_MODIFIERS=0`（以及 KWin ≤ 6.3 专用精准 AMS 垫片 `libmaleoon_kwin_drm_shim.so`）**：解决 `hisi-dpu` 内核驱动声明 `ADDFB2_MODIFIERS=1` 但平面 `IN_FORMATS` blob 仅含 0 个 modifier 导致的 KWin 6 黑屏问题。KWin ≥ 6.4（如 Fedora 45 Plasma 6.8）直接通过 `KWIN_DRM_USE_MODIFIERS=0` 满血运行 Atomic Mode Setting 且完整保留 `cap_sys_nice+ep`；针对 KWin ≤ 6.3（如 Debian 13 Plasma 6.3.6）的 `DrmPlane::init()` 忽略 `KWIN_DRM_USE_MODIFIERS=0` 缺陷，安装脚本 / DEB 会自动仅对 `kwin_wayland` 预加载极简 `libmaleoon_kwin_drm_shim.so`（通过 `DRM_IOCTL_VERSION` 仅对 `hisi`/`kirin` DRM 节点拦截 `DRM_CAP_ADDFB2_MODIFIERS -> 0`、不误伤副卡，且在进入 `kwin_wayland` 时由库构造函数自动从 `LD_PRELOAD` 剔除自身、零子进程泄漏），使 KWin ≤ 6.3 同样运行在完整的 **Atomic Mode Setting** 下，彻底消除传统 KMS（`KWIN_DRM_NO_AMS=1`）下的光标闪烁与显示不全，并通过 `dpkg` 触发器在 `kwin-wayland` 升级至 ≥ 6.4 后自动撤除垫片并恢复 `/usr/bin/kwin_wayland` 的 `cap_sys_nice+ep`。
   - **KWin ≥ 6.4 刷新率自适应提交裕量（`src/maleoon_kwin_margin.c` → `/usr/lib/systemd/user-environment-generators/90-maleoon910-kwin-margin`）**：零依赖原生 C 生成器（< 1 ms 启动），仅在 **Linux 5.10 原厂 `hisi-dpu` 内核**下生效（检测到 Linux 6.x+ 或 `charlotte_dpu_drm` 时自动跳过，保留 KWin 原生提交裕量与完整帧预算），解决 KWin 6.4+（如 Fedora 45 Plasma 6.8）`DrmCommitThread` 默认仅在 vblank 前 `1.0 ms` 提交原子翻页、超出华为 5.10 `hisi-dpu` 锁存窗口导致 60Hz 屏幕整机锁死在 `30 FPS` 的问题。每次会话启动时自动匹配当前已连接的物理 DRM 接口与 `~/.config/kwinoutputconfig.json`（新用户/登录界面自动回退探测 DRM 接口首选模式），按 `clamp(0.36 × 帧周期, 3000, 6000) μs` 动态计算 `KWIN_DRM_OVERRIDE_SAFETY_MARGIN`（60Hz → `6000 μs` 实测恢复满血 `60 FPS` / `99.74%` 命中率、75Hz → `4800 μs`、100Hz → `3600 μs`、120Hz+ → `3000 μs`），兼顾满帧与高刷屏渲染余量，支持 Plasma 6.4+ 及未来 Plasma 7+，自动尊重用户手动覆盖、对 KWin ≤ 6.3 无侵入。
   - **`KWIN_COMPOSE=O2ES` 与 `KWIN_DISABLE_VULKAN=1`**：强制 KWin 合成器使用 Maleoon 910 GLES 3.2，防止抢占 `/dev/dri/card0`（不影响客户端应用正常使用 Vulkan 1.2）。
   - **`XWAYLAND_NO_GLAMOR=1`**：上游发行版 `Xwayland` 缺少华为/麒麟原厂 `glamor_get_soc_type` 补丁，使用 `wl_shm` 提交可彻底避免 24-bit `XR24` X11 窗口（如蓝信等）花屏，同时 X11 3D/GLX/EGL 应用通过 GLVND 自动走 Mesa `llvmpipe`（OpenGL 4.6）。
   - **完整保留 `kwin_wayland` 的 `cap_sys_nice+ep` 并兼容 `plasma-keyboard`**：因不再使用 `LD_LIBRARY_PATH`，无需剥离系统二进制文件能力位；通过在登录与用户会话 KWin drop-in 中前置 `PATH=/usr/libexec/maleoon910-bin:...`（不覆写上游 `ExecStart=`），解决 `AT_SECURE=1` 剥离 `LD_PRELOAD` 导致 `plasma-keyboard` 崩溃的问题。

---

## 兼容性声明

### 1. 芯片与机型兼容性

| 硬件平台 / 擎云机型 | GPU 与内核设备 | 支持状态 | 说明 |
| :--- | :--- | :---: | :--- |
| **麒麟 9000C 机型**<br>（如擎云 W515x / W585x / L540 等） | **Maleoon 910**<br>`/dev/hvgr0` + `hisi-dpu` | **已验证支持** | 已在麒麟 9000C + 原厂 `5.10.97-33-9000c` 内核上完整实测通过。跨批次机器请使用 `extract-blobs.sh` 从各自原厂分区提取匹配内核的闭源库与固件。 |
| **其他 Maleoon 架构麒麟 SoC**<br>（如 Maleoon 910 衍生版 / 920 等） | **Maleoon 家族**<br>`/dev/hvgr0` + `libGFX_hisi` | **未实测 / 理论可适配** | 需提取目标设备自身的闭源驱动与固件，并复核 DRM 驱动名（决定 `*_gbm.so` 文件名）及 HEBC 双平面公式。 |
| **麒麟 9006C / 麒麟 990 机型**<br>（如擎云 L420 / L410 / W515） | **ARM Mali-G78 / Mali-G76**<br>`/dev/mali0` | **不支持** | GPU 硬件架构、内核驱动（Mali `kbase`）与闭源用户态库完全不同。 |
| **鲲鹏 920 + 独显机型**<br>（如擎云 W510 / W525 等） | **AMD / 景嘉微 / 其他独立显卡** | **不适用** | 使用标准独立显卡驱动栈，无需本项目。 |

### 2. 内核与发行版兼容性

- **内核要求**：**必须**运行包含华为 `hvgr`（`/dev/hvgr0`）与 `hisi-dpu`（`/dev/dri/card0`、`/dev/dri/renderD128`）驱动的原厂内核（实测基线：`5.10.97-33-9000c`）。
- **已实测系统**：
  - **Fedora 45 (`aarch64`, `/usr/lib64`)**：KDE Plasma 6.8 (Wayland) + Plasma Login Manager + Mesa 26.2 + libglvnd 1.7（完整实机通过）
  - **Debian 13 (`trixie`, `arm64`, `/usr/lib/aarch64-linux-gnu`)**：SDDM (X11) + KDE Plasma 6.3.6 (Wayland) + Mesa 25.0.7 + libglvnd 1.7（完整实机通过）
  - **Debian Testing (`forky`, `arm64`, `/usr/lib/aarch64-linux-gnu`)**：SDDM (X11) + KDE Plasma 6.7.4 (Wayland) + Mesa 26.2.8 + libglvnd 1.7（完整实机通过）
- **其他 aarch64 发行版（Ubuntu / Arch Linux ARM / openSUSE 等）**：需满足 `libglvnd` + **Mesa ≥ 21.2**（外部 GBM 后端插件接口）。`Makefile`、`install.sh` 及全部运行时脚本已将 `LIBDIR` 参数化（自动探测 `/usr/lib/aarch64-linux-gnu` 与 `/usr/lib64`，也支持 `LIBDIR=...` / `--libdir` 手动指定），并自动适配 Xorg 登录管理器与 KWin ≤ 6.3。

### 3. 图形栈与应用支持现状

| 组件 / 应用类别 | 状态 | 说明 |
| :--- | :---: | :--- |
| **`kwin_wayland` 合成器 / Plasma Login** | **硬件加速** | 原生 GLVND + `hisi-dpu_gbm.so`，零 `LD_LIBRARY_PATH`，保留 `cap_sys_nice+ep` |
| **`plasmashell` / Qt6 Quick / Kirigami** | **硬件加速** | Maleoon 910 GLES 3.2 + HEBC 双平面零拷贝 DMA-BUF |
| **原生未修改 Firefox** | **硬件加速** | 零 `about:config` 修改、零包装脚本，开箱即得 **硬件 WebRender + WebGL 2.0 / 1.0** |
| **QtWebEngine 6.11 / Electron / Chromium (Wayland)** | **硬件加速** | 原生 `hisi-dpu_gbm.so` 支持完整 **GPU 合成 + WebGL 2.0 / 1.0**（已实测 Falkon 与 Antigravity，无需 `--disable-gpu-compositing`） |
| **GTK4 / GSK 应用** | **硬件加速** | Maleoon 910 GLES 3.2 + HEBC 双平面零拷贝 DMA-BUF |
| **Flatpak 沙箱应用（GTK4 / Qt / Vulkan）** | **硬件加速** | 自动挂载标准 `org.freedesktop.Platform.GL.host//1.4` 扩展（EGL/GLES 3.2、GBM `hisi-dpu`、Vulkan `Maleoon 910` 全部就绪，已实测 `Flatseal` / GNOME 50） |
| **Vulkan 1.2 应用（X11 & Wayland）** | **硬件加速** | 通过 `/etc/vulkan/icd.d/maleoon_vulkan.json` 直接调用 `libhvgr.so` |
| **`Xwayland`（2D X11 & GLX/X11-EGL）** | **兼容稳定** | 2D 走 `XWAYLAND_NO_GLAMOR=1`（无花屏），X11 GLX / EGL / Surfaceless 自动无缝回落系统 Mesa OpenGL 4.6 |
| **强依赖桌面 OpenGL 的 Wayland 应用（如 OBS）** | **标准 GLVND 切换** | 无需劫持脚本，可用 `__EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json` 或 `QT_QPA_PLATFORM=xcb` 直接切换 Mesa |

---

## 快速开始

### 前置条件
- 目标 Linux 系统已安装 `gcc`、`make`、`libglvnd-egl`、`libglvnd-gles`、`mesa-libgbm`、`libwayland-client`、`libwayland-egl`、`libdrm`，并运行带 `/dev/hvgr0` 与 `hisi-dpu` 的原厂内核。

### 步骤 1：从你本机原厂麒麟 / UOS 分区提取闭源驱动

**情况 A：直接在原厂麒麟 / UOS 系统中提取并导出本地私有包**
```bash
git clone https://github.com/charlotte-linux/maleoon910-wayland-compat.git
cd maleoon910-wayland-compat
./scripts/extract-blobs.sh --from / --pack
# 生成 dist/maleoon910-blobs-local.tar.gz（仅限本机跨分区自用，勿上传公开仓库）
```
切到目标系统（如 Fedora）后恢复闭源包：
```bash
./scripts/extract-blobs.sh --from-tarball /path/to/maleoon910-blobs-local.tar.gz
```

**情况 B：在 Fedora / 目标 Linux 中直接挂载原厂分区提取**（若目标 Debian/Ubuntu/Deepin 系统已安装了麒麟原厂内核 `.deb` 及其依赖 `hw-maleoon-910` + `hw-osal`，也可直接在本机运行 `./scripts/extract-blobs.sh --from /`，无需挂载原厂分区；`v1.2.12+` 的 `.deb` 与 `hw-maleoon-910` 零冲突共存）
```bash
sudo mkdir -p /mnt/kylin
sudo mount -o ro /dev/<你的原厂系统根分区> /mnt/kylin
./scripts/extract-blobs.sh --from /mnt/kylin
sudo umount /mnt/kylin
```

### 步骤 2：编译并安装

**方式一（Fedora 推荐）：本地构建个人 RPM 安装**
```bash
sudo dnf install rpm-build gcc make
./scripts/build-rpm.sh
sudo dnf install --nogpgcheck ./dist/maleoon910-wayland-compat-*.aarch64.rpm
```

**方式二（Debian / Ubuntu 推荐）：本地构建个人 DEB 安装**
```bash
sudo apt update && sudo apt install build-essential dpkg
./scripts/build-deb.sh
sudo apt install ./dist/maleoon910-wayland-compat_*_arm64.deb
```
> DEB 包内置 `dpkg` Flatpak 与 `kwin_wayland` 触发器，在 Debian 13 等 KWin ≤ 6.3 环境自动启用 `libmaleoon_kwin_drm_shim.so` 开启完整 Atomic Mode Setting（无光标闪烁），并在卸载时自动恢复 `cap_sys_nice+ep` 且保留防黑屏回退配置。

**方式三（通用脚本）：直接编译安装（适用于 Arch Linux ARM 等任意 aarch64 发行版）**
```bash
make
sudo ./scripts/install.sh
```
> 若从原厂系统跨分区安装到挂载在 `/mnt` 的目标发行版，可执行 `sudo ./scripts/install.sh --target /mnt`。

### 步骤 3：验证硬件加速

重启或重新登录 **KDE Plasma (Wayland)** 后，运行内置只读自检命令：
```bash
maleoon910-verify
```
或手动查看：
```bash
eglinfo -p wayland -B | grep -E "vendor|renderer|version"
eglinfo -p gbm -B | grep -E "vendor|renderer|version"
eglinfo -p surfaceless -B | grep -E "vendor|renderer|version"
vulkaninfo --summary
```
正常输出应包含：
- `wayland` 与 `gbm`：`EGL vendor string: HUAWEI`、`OpenGL ES profile renderer: Maleoon 910`、`OpenGL ES 3.2 B250 (Maleoon 0.8.0)`
- `surfaceless`：`EGL vendor string: Mesa Project`（自动回落，不冲突）
- Vulkan 设备列表出现 `Maleoon 910`

---

## 调试与一键卸载

- **调试日志**：给单个应用加 `MALEOON_WL_DEBUG=1` 启动即可查看桥接、GLVND 与 GBM 插件日志（默认静默无输出）。
- **单应用强制切回 Mesa**：用标准 GLVND 变量即可，无需任何包装脚本：
  ```bash
  __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json <应用>
  ```
- **Flatpak GL 扩展手动管理**（通常由 RPM / 开机同步服务自动完成）：
  ```bash
  /usr/libexec/maleoon910-sync-flatpak-gl status
  sudo /usr/libexec/maleoon910-sync-flatpak-gl install --force
  # 若不希望全局注入 LD_PRELOAD，可改为按应用精准配置：
  sudo /usr/libexec/maleoon910-sync-flatpak-gl uninstall
  sudo /usr/libexec/maleoon910-sync-flatpak-gl install --no-global-override --app com.github.tchx84.Flatseal
  ```
- **非 KDE Wayland 桌面（GNOME / Sway / Hyprland 等）**：GLVND 与 GBM 插件自动生效，需要硬件加速的 Wayland 客户端可通过内置启动器 `maleoon910-run <应用>` 注入零拷贝协议桥接库。
- **仅临时关闭客户端协议桥接（保留 KWin 硬合成）**：`sudo rm -f /etc/xdg/plasma-workspace/env/90-maleoon910.sh`
- **完整卸载**：
  - Fedora (RPM)：`sudo dnf remove maleoon910-wayland-compat`
  - Debian / Ubuntu (DEB)：`sudo apt remove maleoon910-wayland-compat`（卸载时自动恢复 `kwin_wayland` 的 `cap_sys_nice+ep` 并为 KWin ≤ 6.3 保留防黑屏回退配置；如需彻底清除所有配置，请执行 `sudo apt purge maleoon910-wayland-compat`）
  - 脚本安装：`sudo ./scripts/uninstall.sh`（追加 `--purge` 可同时移除 `KWIN_DRM_USE_MODIFIERS=0` 与 `KWIN_DRM_NO_AMS=1`）

## License

本项目原创源码、构建脚本与配置模板采用 [MIT License](LICENSE) 开源。
