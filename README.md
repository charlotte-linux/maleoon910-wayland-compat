# maleoon910-wayland-compat

适用于麒麟 9000C（Maleoon 910 GPU + `hisi-dpu`）的开源 Wayland 图形兼容层。

通过标准的 **GLVND EGL Vendor ICD**、**Mesa GBM 后端插件**、**Wayland 零拷贝协议桥接** 与 **Flatpak GL 扩展**，让现代 aarch64 Linux 发行版上的 KDE Plasma 6、Qt6 / QtWebEngine、Electron / Chromium、GTK4、原生 Firefox 与 Flatpak 应用开箱使用 Maleoon 910 硬件加速，不覆盖系统 Mesa 文件，也不需要 `LD_LIBRARY_PATH` 劫持或剥离 `kwin_wayland` 的 `cap_sys_nice` 能力位。

> 本项目为非官方独立开源兼容层（MIT 协议），与华为及麒麟软件无关联。仓库**不包含任何华为或麒麟闭源驱动与固件**，需使用内置脚本从本人合法拥有的设备原厂系统中本地提取。

## 兼容性

### 硬件与内核

| 项目 | 支持情况 | 说明 |
| :--- | :--- | :--- |
| 麒麟 9000C（Maleoon 910） | 已验证 | 需要 `/dev/hvgr0` 与 `hisi-dpu`（支持原厂 `5.10.97-33-9000c` 以及社区主线 [linux-kirin9000c-lts](https://github.com/charlotte-linux/linux-kirin9000c-lts) 6.18 + [kirin9000c-hvgr-dkms](https://github.com/charlotte-linux/kirin9000c-hvgr-dkms)） |
| 其他 Maleoon SoC | 未实测 | 需提取目标设备自身闭源库，并核对 DRM 驱动名与 HEBC 布局 |
| 麒麟 9006C / 990（Mali GPU） | 不支持 | GPU 架构与驱动栈完全不同 |
| 鲲鹏 920 + 独显机型 | 不适用 | 直接使用标准独显驱动栈即可 |

### 发行版（要求 `libglvnd` + Mesa ≥ 21.2）

- **Fedora 45（`aarch64`）**：KDE Plasma 6.8 Wayland + Plasma Login + Mesa 26.2（实测通过）
- **Debian 13（`trixie`, `arm64`）**：SDDM X11 + KDE Plasma 6.3.6 Wayland + Mesa 25.0（实测通过）
- **Debian Testing（`forky`, `arm64`）**：SDDM X11 + KDE Plasma 6.7.4 Wayland + Mesa 26.2（实测通过）
- **Ubuntu / Arch Linux ARM / openSUSE 等**：支持自动探测 `LIBDIR`（`/usr/lib64` 或 `/usr/lib/aarch64-linux-gnu`），也支持通过 `LIBDIR=...` 手动指定

### 应用支持

| 类别 | 状态 | 说明 |
| :--- | :--- | :--- |
| `kwin_wayland` / Plasma Login / `plasmashell` | 硬件加速 | 原生 GLVND + `hisi-dpu_gbm.so`，HEBC 双平面零拷贝 |
| Firefox（原生未修改） | 硬件加速 | 开箱硬件 WebRender + WebGL 1/2，无需改 `about:config` |
| Qt6 / QtWebEngine / Chromium / Electron | 硬件加速 | 原生 Wayland GPU 合成与 WebGL，无需 `--disable-gpu-compositing` |
| GTK4 / GSK | 硬件加速 | Maleoon 910 GLES 3.2 |
| Flatpak 应用（GTK4 / Qt / Vulkan） | 硬件加速 | 自动挂载 `org.freedesktop.Platform.GL.host//1.4`，仅需 `--device=dri` |
| Vulkan 1.2（Wayland / X11） | 硬件加速 | 通过 `/etc/vulkan/icd.d/maleoon_vulkan.json` 调用 `libhvgr.so` |
| Xwayland / X11 3D 应用 | 兼容稳定 | 2D 走 `XWAYLAND_NO_GLAMOR=1` 防花屏；GLX / X11-EGL 自动回落 Mesa |
| 依赖桌面 OpenGL 的应用（如 OBS） | 按需切回 Mesa | 用标准 GLVND 环境变量切换，详见下方「调试与排错」 |

## 安装步骤

### 1. 准备构建依赖

目标系统需要：`gcc`、`make`、`libglvnd-egl`、`libglvnd-gles`、`mesa-libgbm`（Debian/Ubuntu 为 `libgbm1`）、`libwayland-client`、`libwayland-egl`、`libdrm`。

### 2. 提取原厂闭源驱动

**方式 A：在原厂麒麟 / UOS 系统中打包，再带到目标系统**

```bash
git clone https://github.com/charlotte-linux/maleoon910-wayland-compat.git
cd maleoon910-wayland-compat
./scripts/extract-blobs.sh --from / --pack
# 生成 dist/maleoon910-blobs-local.tar.gz（仅限本机自用，切勿公开上传）
```

切到目标 Linux 后导入：

```bash
./scripts/extract-blobs.sh --from-tarball /path/to/maleoon910-blobs-local.tar.gz
```

**方式 B：在目标 Linux 中只读挂载原厂根分区直接提取**

```bash
sudo mkdir -p /mnt/kylin
sudo mount -o ro /dev/<原厂系统根分区> /mnt/kylin
./scripts/extract-blobs.sh --from /mnt/kylin
sudo umount /mnt/kylin
```

> 若 Debian / Ubuntu 本机已安装原厂内核配套的 `hw-maleoon-910` 与 `hw-osal`，可直接运行 `./scripts/extract-blobs.sh --from /`，无需挂载原厂分区。

### 3. 编译并安装

**Fedora（推荐构建本地 RPM）：**

```bash
sudo dnf install rpm-build gcc make
./scripts/build-rpm.sh
sudo dnf install --nogpgcheck ./dist/maleoon910-wayland-compat-*.aarch64.rpm
```

**Debian / Ubuntu（推荐构建本地 DEB）：**

```bash
sudo apt update && sudo apt install build-essential dpkg
./scripts/build-deb.sh
sudo apt install ./dist/maleoon910-wayland-compat_*_arm64.deb
```

**Arch Linux ARM 等其他发行版（通用脚本）：**

```bash
make
sudo ./scripts/install.sh
# 跨分区安装到 /mnt 时追加：--target /mnt
```

### 4. 验证

重启或重新登录 KDE Plasma (Wayland) 后执行自检：

```bash
maleoon910-verify
```

也可以手动核对：

```bash
eglinfo -p wayland -B | grep -E "vendor|renderer|version"
eglinfo -p gbm -B | grep -E "vendor|renderer|version"
eglinfo -p surfaceless -B | grep -E "vendor|renderer|version"
vulkaninfo --summary
```

预期结果：
- `wayland` / `gbm`：`EGL vendor string: HUAWEI`，渲染器 `Maleoon 910`（`OpenGL ES 3.2`）
- `surfaceless`：`EGL vendor string: Mesa Project`（说明回落正常，无冲突）
- `vulkaninfo` 列表中出现 `Maleoon 910`

## 架构概览

| 组件 | 产物路径 | 作用 |
| :--- | :--- | :--- |
| GLVND EGL ICD | `<libdir>/libEGL_maleoon910.so.0` | 接入系统 `libglvnd`，仅接管 Wayland 与 Maleoon GBM；补齐 EGL 1.5、DMA-BUF 同步、GLSL 兼容修正与 `XR24` alpha 处理 |
| Mesa GBM 后端 | `<libdir>/gbm/hisi-dpu_gbm.so` | 实现 Mesa GBM ABI v1，接管 `hisi-dpu` 节点并修正 fourcc / modifier 导入，支持 KWin 与 Chromium/QtWebEngine 硬件合成 |
| Wayland 协议桥接 | `<libdir>/maleoon910-gles/libmaleoon_wl_bridge.so` | 将原厂私有 `maleoon_buffer_sharing` 实时翻译为 `zwp_linux_dmabuf_v1`（含 HEBC 布局），修复退出期 UAF 与 `xdg_surface` 竞态 |
| Flatpak GL 扩展 | `org.freedesktop.Platform.GL.host//1.4` | 通过 `/dev/dri/hvgr0` 硬链接与标准 Flatpak GL 扩展在 `--device=dri` 下提供加速，无需 `--device=all` |
| KWin 辅助与环境配置 | `config/`、`maleoon910-kwin-margin` | 适配 KWin ≤ 6.3 AMS 垫片、5.10 内核 60Hz+ 动态提交裕量及 `XWAYLAND_NO_GLAMOR=1` |

更详细的实现细节、踩坑记录与调试开关见 [docs/architecture.md](docs/architecture.md)。

## 调试与排错

- **单应用切回 Mesa（例如 OBS 等强依赖桌面 OpenGL 的程序）**：
  ```bash
  __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json <命令>
  ```
- **开启单应用调试日志**（默认完全静默）：
  ```bash
  MALEOON_WL_DEBUG=1 <命令>
  ```
- **非 KDE Wayland 合成器（GNOME / Sway / Hyprland）**：GLVND 与 GBM 自动生效，客户端可用内置启动器注入协议桥接：
  ```bash
  maleoon910-run <命令>
  ```
- **Flatpak GL 扩展手动管理**（通常由 RPM/DEB 触发器与开机服务自动维护）：
  ```bash
  /usr/libexec/maleoon910-sync-flatpak-gl status
  sudo /usr/libexec/maleoon910-sync-flatpak-gl install --force

  # 若不希望全局注入，可改为只给指定 Flatpak 应用启用：
  sudo /usr/libexec/maleoon910-sync-flatpak-gl uninstall
  sudo /usr/libexec/maleoon910-sync-flatpak-gl install --no-global-override --app com.github.tchx84.Flatseal
  ```
- **仅临时关闭客户端协议桥接（保留 KWin 硬件合成）**：
  ```bash
  sudo rm -f /etc/xdg/plasma-workspace/env/90-maleoon910.sh
  ```

## 卸载

- **Fedora**：`sudo dnf remove maleoon910-wayland-compat`
- **Debian / Ubuntu**：`sudo apt remove maleoon910-wayland-compat`（彻底清除防黑屏回退配置用 `apt purge`）
- **通用脚本安装**：`sudo ./scripts/uninstall.sh`（追加 `--purge` 一并清理 KWin 环境变量）

## 配套项目

- **主线 6.18 内核**：[charlotte-linux/linux-kirin9000c-lts](https://github.com/charlotte-linux/linux-kirin9000c-lts)
- **Maleoon 910 内核模块**：[charlotte-linux/kirin9000c-hvgr-dkms](https://github.com/charlotte-linux/kirin9000c-hvgr-dkms)
- **无串口安全引导工具**：[charlotte-linux/kirin9000c-boot-harness](https://github.com/charlotte-linux/kirin9000c-boot-harness)
- **声卡音频路由修复**：[charlotte-linux/kirin9000c-linux-audio](https://github.com/charlotte-linux/kirin9000c-linux-audio)
- **Fedora TuneD CPU 调频配置**：[meanlint/kirin9000c-fedora-tuning](https://github.com/meanlint/kirin9000c-fedora-tuning)（台式机用户也可直接停用 `tuned`）

## 许可证

原创源码、构建脚本与配置模板采用 [MIT License](LICENSE) 开源。
