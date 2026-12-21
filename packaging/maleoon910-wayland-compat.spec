%global debug_package %{nil}
%global __strip /bin/true
%global __brp_strip /bin/true
%global __brp_strip_comment_note /bin/true
%global __brp_strip_static_archive /bin/true
%global __brp_check_rpaths %{nil}
%global __brp_mangle_shebangs %{nil}
%global _build_id_links none

Name:           maleoon910-wayland-compat
Version:        2.0.0
Release:        1%{?dist}
Summary:        Kirin 9000C Maleoon 910 GPU zero-LD_PRELOAD GLVND, Mesa GBM & Flatpak GL compatibility layer
License:        MIT and Proprietary
ExclusiveArch:  aarch64
Source0:        maleoon910-wayland-compat-%{version}-local.tar.gz

AutoReqProv:    no
Requires:       libglvnd-egl
Requires:       libglvnd-gles
Requires:       mesa-libgbm
Requires:       libwayland-client
Requires:       libwayland-server
Requires:       libwayland-egl
Requires:       libdrm

%description
Locally built package combining user-extracted Huawei Maleoon 910 GPU userspace
libraries and firmware with a native GLVND EGL Vendor ICD
(/usr/lib64/libEGL_maleoon910.so.0 + /usr/share/glvnd/egl_vendor.d/10_maleoon910.json),
a native Mesa GBM backend plugin (/usr/lib64/gbm/hisi-dpu_gbm.so), a zero-copy
Wayland protocol bridge (maleoon_buffer_sharing v5 <-> zwp_linux_dmabuf_v1 with
HEBC 2-plane layout), and an NVIDIA-style standard Flatpak GL extension
(runtime/org.freedesktop.Platform.GL.host/aarch64/1.4).

Enables hardware acceleration across KDE Plasma Wayland (kwin_wayland, Plasma
Login Manager, plasmashell, Qt6, QtWebEngine, GTK4, stock Firefox WebRender &
WebGL 1/2), Flatpak applications (EGL/GLES 3.2, GBM, Vulkan), and Vulkan 1.2
with zero LD_LIBRARY_PATH overrides, while seamlessly allowing X11/Xwayland/
Surfaceless EGL and GLX clients to fall through to system Mesa without
overwriting any system Mesa/GLVND files or stripping kwin_wayland capabilities.

%prep
%setup -q -n maleoon910-wayland-compat-%{version}

%build
make LIBDIR=%{_libdir} clean all

%install
rm -rf %{buildroot}
mkdir -p %{buildroot}%{_libdir}/maleoon910 \
         %{buildroot}%{_libdir}/maleoon910-gles \
         %{buildroot}%{_libdir}/gbm \
         %{buildroot}/usr/share/glvnd/egl_vendor.d \
         %{buildroot}/vendor/firmware \
         %{buildroot}/etc

cp -a --no-preserve=ownership blobs/usr/lib64/maleoon910/. %{buildroot}%{_libdir}/maleoon910/
cp -a --no-preserve=ownership blobs/vendor/firmware/jmcp_riscv_cf.bin %{buildroot}/vendor/firmware/
install -Dm644 blobs/vendor/firmware/jmcp_riscv_cf.bin %{buildroot}/usr/lib/firmware/jmcp_riscv_cf.bin
build/maleoon910-elf-patch \
    %{buildroot}%{_libdir}/maleoon910/libGFX_hisi.so.0.8.0 \
    %{buildroot}%{_libdir}/maleoon910/libhvgr.so

install -Dm755 build/libEGL_maleoon910.so.0 %{buildroot}%{_libdir}/libEGL_maleoon910.so.0
install -Dm755 build/hisi-dpu_gbm.so %{buildroot}%{_libdir}/gbm/hisi-dpu_gbm.so
install -Dm644 config/glvnd/egl_vendor.d/10_maleoon910.json %{buildroot}/usr/share/glvnd/egl_vendor.d/10_maleoon910.json

install -Dm755 build/libm_drm.so %{buildroot}%{_libdir}/maleoon910/libm_drm.so
install -Dm755 build/libmaleoon_wl_cli.so.0 %{buildroot}%{_libdir}/maleoon910/libmaleoon_wl_cli.so.0
install -Dm755 build/libvulkan_maleoon910.so %{buildroot}%{_libdir}/maleoon910/libvulkan_maleoon910.so
install -Dm755 build/libmaleoon_kwin_drm_shim.so %{buildroot}%{_libdir}/maleoon910-gles/libmaleoon_kwin_drm_shim.so

for d in environment.d ld.so.conf.d profile.d udev vulkan; do
    mkdir -p "%{buildroot}/etc/$d"
    cp -a --no-preserve=ownership "config/$d/." "%{buildroot}/etc/$d/"
done
if [ "%{_libdir}" != "/usr/lib64" ]; then
    for cfg in \
        "%{buildroot}/etc/vulkan/icd.d/maleoon_vulkan.json" \
        "%{buildroot}/etc/ld.so.conf.d/99-maleoon910.conf"; do
        [ -f "$cfg" ] && sed -i "s|/usr/lib64|%{_libdir}|g" "$cfg"
    done
fi

install -Dm644 scripts/lib-common.sh %{buildroot}/usr/libexec/maleoon910-lib.sh
install -Dm755 scripts/maleoon910-run.sh %{buildroot}/usr/bin/maleoon910-run
install -Dm755 scripts/verify.sh %{buildroot}/usr/bin/maleoon910-verify
install -Dm755 scripts/sync-flatpak-gl.sh %{buildroot}/usr/libexec/maleoon910-sync-flatpak-gl
install -Dm755 build/maleoon910-kwin-margin %{buildroot}/usr/lib/systemd/user-environment-generators/90-maleoon910-kwin-margin
install -Dm644 config/systemd-system/maleoon910-flatpak-gl.service %{buildroot}/usr/lib/systemd/system/maleoon910-flatpak-gl.service
mkdir -p %{buildroot}/var/lib/maleoon910-wayland-compat
install -Dm644 README.md %{buildroot}/usr/share/doc/%{name}/README.md
install -Dm644 LICENSE %{buildroot}/usr/share/licenses/%{name}/LICENSE

%post
if [ -f /usr/libexec/maleoon910-lib.sh ]; then
    . /usr/libexec/maleoon910-lib.sh
    maleoon_configure_kwin_ams "" "%{_libdir}" || true
fi
/sbin/ldconfig
if command -v udevadm >/dev/null 2>&1; then
    udevadm control --reload-rules 2>/dev/null || true
    udevadm trigger --subsystem-match=misc --subsystem-match=drm 2>/dev/null || true
fi
# Enable first-boot Flatpak GL extension sync service (runs only when stamp is absent)
if command -v systemctl >/dev/null 2>&1; then
    systemctl enable maleoon910-flatpak-gl.service >/dev/null 2>&1 || true
else
    mkdir -p /etc/systemd/system/multi-user.target.wants
    ln -sf /usr/lib/systemd/system/maleoon910-flatpak-gl.service \
        /etc/systemd/system/multi-user.target.wants/maleoon910-flatpak-gl.service
fi

%posttrans
# Remove any leftover v1.x files not owned by RPM (e.g. from prior install.sh)
if [ -f /usr/libexec/maleoon910-lib.sh ]; then
    . /usr/libexec/maleoon910-lib.sh
    maleoon_cleanup_legacy_paths "" "%{_libdir}"
fi
# Sync on live systems; on offline/chroot installs, keep stamp if driver binaries
# are unchanged, otherwise clear stamp so maleoon910-flatpak-gl.service runs on first boot.
if [ -x /usr/libexec/maleoon910-sync-flatpak-gl ]; then
    /usr/libexec/maleoon910-sync-flatpak-gl install --rpm-hook || true
fi

%filetriggerin -- /usr/bin/flatpak
if [ -x /usr/libexec/maleoon910-sync-flatpak-gl ]; then
    /usr/libexec/maleoon910-sync-flatpak-gl install --rpm-hook || true
fi

%filetriggerin -- /usr/bin/kwin_wayland
if [ -f /usr/libexec/maleoon910-lib.sh ]; then
    . /usr/libexec/maleoon910-lib.sh
    maleoon_configure_kwin_ams "" "%{_libdir}" || true
fi

%preun
if [ "$1" -eq 0 ]; then
    if command -v systemctl >/dev/null 2>&1; then
        systemctl disable maleoon910-flatpak-gl.service >/dev/null 2>&1 || true
    fi
    rm -f /etc/systemd/system/multi-user.target.wants/maleoon910-flatpak-gl.service
    rm -f /etc/systemd/user/plasma-kwin_wayland.service.d/11-maleoon910-no-ams.conf \
          /etc/systemd/user/plasma-kwin_wayland.service.d/11-maleoon910-ams.conf
    if [ -f /usr/libexec/maleoon910-lib.sh ]; then
        . /usr/libexec/maleoon910-lib.sh
        maleoon_restore_kwin_cap ""
        maleoon_write_kwin_no_ams_fallback "" "rm -f /etc/environment.d/91-kwin-hisi-drm-no-ams.conf" || true
    fi
    if [ -x /usr/libexec/maleoon910-sync-flatpak-gl ]; then
        /usr/libexec/maleoon910-sync-flatpak-gl uninstall --rpm-hook || true
    fi
fi

%postun
/sbin/ldconfig
if [ "$1" -eq 0 ]; then
    rm -f /dev/dri/hvgr* 2>/dev/null || true
fi
# Preserve KWIN_DRM_USE_MODIFIERS=0 on full uninstall on Kirin 9000C so falling
# back to stock Mesa KDE Plasma 6 Wayland does not black-screen.
if [ "$1" -eq 0 ] && [ -e /dev/hvgr0 ] && [ ! -f /etc/environment.d/90-kwin-hisi-drm.conf ]; then
    mkdir -p /etc/environment.d
    cat > /etc/environment.d/90-kwin-hisi-drm.conf <<'CONF'
# Preserved on uninstall on Kirin 9000C (hisi-dpu) so stock Mesa KDE Plasma 6
# Wayland still boots without black screen. Safe to delete manually if unwanted.
KWIN_DRM_USE_MODIFIERS=0
CONF
fi

%files
%license /usr/share/licenses/%{name}/LICENSE
%doc /usr/share/doc/%{name}/README.md
/usr/bin/maleoon910-run
/usr/bin/maleoon910-verify
/usr/libexec/maleoon910-lib.sh
/usr/libexec/maleoon910-sync-flatpak-gl
/usr/lib/systemd/user-environment-generators/90-maleoon910-kwin-margin
/usr/lib/systemd/system/maleoon910-flatpak-gl.service
%dir /var/lib/maleoon910-wayland-compat
/vendor/firmware/jmcp_riscv_cf.bin
/usr/lib/firmware/jmcp_riscv_cf.bin
%{_libdir}/libEGL_maleoon910.so.0
%{_libdir}/gbm/hisi-dpu_gbm.so
/usr/share/glvnd/egl_vendor.d/10_maleoon910.json
%{_libdir}/maleoon910/
%{_libdir}/maleoon910-gles/
%config(noreplace) /etc/ld.so.conf.d/99-maleoon910.conf
%config(noreplace) /etc/vulkan/icd.d/maleoon_vulkan.json
%config(noreplace) /etc/udev/rules.d/99-hvgr-maleoon.rules
%config(noreplace) /etc/environment.d/90-kwin-hisi-drm.conf
%config(noreplace) /etc/profile.d/kwin-hisi-drm.sh

%changelog
* Mon Dec 21 2026 maleoon910-wayland-compat contributors - 2.0.0-1
- Eliminate global LD_PRELOAD completely across KDE Plasma, GNOME, Sway, Hyprland, and Flatpak by patching libGFX_hisi.so.0.8.0 and libhvgr.so DT_NEEDED entries in-place (exact-length zero-dependency maleoon910-elf-patch) to blob-private libmaleoon_wl_cli.so.0 and libm_drm.so loaded via RTLD_LOCAL | RTLD_DEEPBIND (plus thin libvulkan_maleoon910.so ICD trampoline).
- Replace toolkit-side xdg_surface LD_PRELOAD guard with root-cause per-wl_surface eglSwapBuffers commit synchronization in libEGL_maleoon910.so.0 + libmaleoon_wl_cli.so.0, removing all KDE-specific LD_PRELOAD env scripts, systemd drop-ins, plasma-keyboard wrapper, and Flatpak LD_PRELOAD overrides.
- Integrate true asynchronous kernel GPU CQ dma_fence / dma_resv sync (HVGR_IOCTL_EXPORT_CQ_SYNC_FD in kirin9000c-hvgr-dkms) into EGL_ANDROID_native_fence_sync (now enabled even for KWin 6 without blocking glFinish stalls), hisi-dpu_gbm.so front-buffer locking, and Wayland wl_surface.commit DMA-BUF attachment, with full backwards compatibility on Linux 5.10.
* Wed Dec 16 2026 maleoon910-wayland-compat contributors - 1.3.7-1
- Fix critical shared-library TLS corruption in RPM/distro builds (Makefile): unconditionally append `-fPIC -shared` after `$(CFLAGS)` for all `.so` targets. Previously, `CFLAGS ?= -O2 -fPIC` was overridden by Fedora's `RPM_OPT_FLAGS` (`redhat-hardened-cc1` defaults to `-fPIE`), causing gcc to emit local-exec `tpidr_el0` TLS accesses instead of dynamic `R_AARCH64_TLSDESC` relocations inside `libEGL_maleoon910.so.0` and overwriting host/glibc TLS on `dlopen()` (crashing `eglinfo` in `__vfscanf_internal` and risking TLS corruption in `kwin_wayland` / client processes).

* Wed Dec 16 2026 maleoon910-wayland-compat contributors - 1.3.6-1
- Align advertised EGL version to 1.5 in libEGL_maleoon910.so.0 (m_eglInitialize + m_eglQueryString(EGL_VERSION)) since all 10 EGL 1.5 core entry points are bridged and libGFX_hisi natively supports the prerequisite KHR/EXT extensions, allowing libepoxy to resolve core epoxy_eglWaitSync() for KWin 6 OffscreenQuickView (Overview / edge-snap Outline) and client explicit sync (wp_linux_drm_syncobj_v1) on Linux 6.x+.
- Omit synchronous-blocking emulated EGL_ANDROID_native_fence_sync from EGL_EXTENSIONS and skip intermediate glFlush -> glFinish upgrades in Wayland KMS compositor processes (maleoon_is_wayland_compositor() in src/maleoon_proc.h, override via MALEOON_COMPOSITOR_NATIVE_FENCE=1), eliminating 10+ main-thread GPU stalls per Overview frame while preserving client-side native fence sync (Electron/Chromium) and compositor-side EGL_SYNC_NATIVE_FENCE_ANDROID fence imports.
- Fix m_eglMakeCurrent() to restore tls_dmabuf_fbo_bound for the newly current EGLContext (querying GL_DRAW_FRAMEBUFFER_BINDING against ctx directly before libglvnd updates TLS), deduplicate redundant glFinish() + eglClientWaitSyncKHR() waits in m_eglDupNativeFenceFDANDROID() via tls_finish_seq, and fall back to glFinish() if eglClientWaitSyncKHR() does not return EGL_CONDITION_SATISFIED_KHR.
- Restrict 90-maleoon910-kwin-margin (KWIN_DRM_OVERRIDE_SAFETY_MARGIN) to vendor 5.10 hisi-dpu kernels (bypassing on Linux 6.x+ / charlotte_dpu_drm so KWin keeps its native DRM safety margin and full compositing budget), and update maleoon910-verify accordingly.

* Wed Dec 16 2026 maleoon910-wayland-compat contributors - 1.3.5-1
- Fix overexposed bright-white / washed-out KDE Plasma taskbar window thumbnails (PipeWire ScreenCast) with missing drop shadows and swapped R/B colors on both Linux 5.10 and 6.18:
  - Preserve the canonical caller-requested DRM fourcc in hisi-dpu_gbm.so (wrap_hisi_bo across m_bo_create / m_bo_import / m_surface_lock_front_buffer), working around libGFX_hisi.so.0.8.0's gbm_bo_create_with_modifiers() clobbering gbm_bo_get_format() to AB24 (for AR24/RA24/BA24) or XB24 (for XR24/RX24/BX24), which caused KWin ScreenCast FBOs to render in swapped RGBx layout with byte 3 zeroed.
  - Track DRM_FORMAT_XRGB8888 (XR24) EGL_LINUX_DMA_BUF_EXT images in libEGL_maleoon910.so.0 and apply GL_TEXTURE_SWIZZLE_A = GL_ONE on GL_TEXTURE_2D targets in GLES 3.0+ contexts (restoring GL_ALPHA per context+texID when reused for non-XR24 images), working around libGFX_hisi sampling XR24 DMA-BUFs with A=0 instead of A=1.0 (which turned Qt6 DropShadow premultiplied blending into additive 2x overexposure).

* Wed Dec 16 2026 maleoon910-wayland-compat contributors - 1.3.4-1
- Add Linux 6.0+ kernel sync_file-backed EGL_ANDROID_native_fence_sync emulation in libEGL_maleoon910.so.0:
  - Modern Chromium / Electron (GbmSurfacelessWayland + SkiaOutputDeviceBufferQueue) skips per-frame glFlush() on single-context UI frames when EGL_ANDROID_native_fence_sync is absent, bypassing v1.3.2's glFlush -> glFinish sync and causing partial-region UI flicker on fast KMS drivers such as Linux 6.18 charlotte-dpu.
  - Probe once via DMA_BUF_IOCTL_EXPORT_SYNC_FILE on a temporary 4x4 GBM buffer to cache an immutable kernel-signaled anon_inode:sync_file (dma_fence_get_stub()); advertise EGL_ANDROID_native_fence_sync only when supported (Linux 6.0+), wrapping real libGFX_hisi EGL_SYNC_FENCE_KHR objects and waiting for GPU completion before exporting the sync_file fd (passing poll, SYNC_IOC_FILE_INFO, SYNC_IOC_MERGE, DMA_BUF_IOCTL_IMPORT_SYNC_FILE, and KMS IN_FENCE_FD cleanly, with zero risk on Linux 5.10 where the probe cleanly returns ENOTTY).
- Flush dirty DMA-BUF FBOs in m_eglMakeCurrent() before switching away to prevent unsynchronized writes across context switches.

* Mon Dec 14 2026 maleoon910-wayland-compat contributors - 1.3.3-1
- Fix KWin 6.7.x (e.g. Debian Testing / Forky Plasma 6.7.4) falling back to QPainter software rendering on Maleoon 910 due to strict GLSL ES 3.00 shader compilation errors (P0008 unknown identifier 'GL_OES_standard_derivatives' in #if, and P0001 #extension directive after non-preprocessor tokens such as precision highp float).
- Enhance m_glShaderSource in libEGL_maleoon910.so.0 for #version 300/310/320 es shaders to rewrite bare GL_OES_standard_derivatives in #if/#elif to defined(GL_OES_standard_derivatives) and hoist late #extension directives right after #version (mapping GL_OES_EGL_image_external -> GL_OES_EGL_image_external_essl3 and dropping core GL_OES_standard_derivatives).

* Fri Dec 11 2026 maleoon910-wayland-compat contributors - 1.3.2-1
- Add surgical DMA-BUF FBO implicit-sync workaround in libEGL_maleoon910.so.0: Huawei's /dev/hvgr0 + dpu_drm kernel driver does not attach a Linux dma_resv exclusive dma_fence to imported dpu_drm DMA-BUFs on glFlush(), causing Chromium / Electron / QtWebEngine (GbmSurfacelessWayland) to hand half-rendered tile buffers to KWin and produce partial-region UI flicker.
- Track EGL_LINUX_DMA_BUF_EXT images -> textures/renderbuffers -> per-context FBOs (Knuth backward-shift sets, zero tombstones) and upgrade glFlush() to glFinish() ONLY when a DMA-BUF FBO was bound/rendered since the last finish (zero overhead for KWin read-only DMA-BUF compositing, PipeWire ScreenCast consumers, Firefox, Qt6, and GTK4; opt-out via MALEOON_NO_DMABUF_SYNC=1).

* Fri Dec 11 2026 maleoon910-wayland-compat contributors - 1.3.1-1
- Eliminate global Flatpak --device=all override by hardlinking /dev/hvgr* to /dev/dri/hvgr* in 99-hvgr-maleoon.rules (same devtmpfs inode) and adding transparent /dev/hvgr* -> /dev/dri/hvgr* fallback for open/open64/openat/openat64/access/faccessat/realpath in libmaleoon_wl_bridge.so (plus maleoon_has_hvgr / maleoon_has_hvgr_rw in GLVND EGL & GBM).
- Flatpak apps now obtain full Maleoon 910 EGL/GLES 3.2 & Vulkan 1.2 hardware acceleration via standard --device=dri while preserving device sandbox isolation (preventing /dev/disk/by-uuid leakage that caused WPS 365 14-30s startup hangs on zram0 UUID changes).
- sync-flatpak-gl.sh defaults to zero --device=all, strips legacy devices=all; from /var/lib/flatpak/overrides/global on upgrade, and cleans /dev/dri/hvgr* on full uninstall.

* Fri Dec 11 2026 maleoon910-wayland-compat contributors - 1.3.0-1
- Full codebase performance, generality, upgrade-safety & modularity refactoring:
  - Eliminate hot-path per-call dlsym() lookups across libmaleoon_wl_bridge.so, hisi-dpu_gbm.so, and libEGL_maleoon910.so.0 via pthread_once()-cached function pointer tables.
  - Replace tombstone/naive-NULL pointer refcount tables in both libmaleoon_wl_bridge.so and libmaleoon_wl_shim.so with a shared Knuth backward-shift open-addressing hash table (src/maleoon_ref_table.h), with lock-free O(1) atomic fast paths for non-deferred proxies, non-fake proxies, and idle pending-release queues.
  - Dynamically discover hisi/kirin DRM primary and render nodes via DRM_IOCTL_VERSION (src/maleoon_drm.h) instead of hardcoding /dev/dri/card0 and /dev/dri/renderD128, and gate wl_bridge, profile.d, and maleoon910-flatpak-gl.service on /dev/hvgr0 for zero side effects on non-Kirin or mainline kernels.
  - Replace Python 90-maleoon910-kwin-margin generator with a zero-dependency C binary (src/maleoon_kwin_margin.c) that filters kwinoutputconfig.json against currently connected /sys/class/drm connectors and supports Plasma 6.4+ and 7+.
  - Add /usr/bin/maleoon910-run helper for non-KDE Wayland desktops (GNOME / Sway / Hyprland), add %%filetriggerin -- /usr/bin/kwin_wayland and safe uninstall preservation of KWIN_DRM_USE_MODIFIERS=0 in the RPM spec, add libwayland-server dependency, stop shipping C sources under %%{_libdir}, and unify shared C/shell helpers (src/maleoon_hisi_loader.h, src/wl_bridge_{main,dmabuf,xdg}.c, scripts/lib-common.sh).

* Fri Dec 11 2026 maleoon910-wayland-compat contributors - 1.2.13-1
- Fix KWin >= 6.4 (e.g. Fedora 45 Plasma 6.8) locking 60 Hz displays to 30.0 FPS on Kirin 9000C (hisi-dpu):
  - KWin 6.4+ DrmCommitThread sleeps until (targetPageflipTime - 1000 us) before calling drmModeAtomicCommit(), which is too late for hisi-dpu's async kernel commit & hardware latch window, causing every frame to miss vblank and halve the compositor framerate (30.0 FPS instead of 60.0 FPS).
  - Add systemd user-environment-generator (/usr/lib/systemd/user-environment-generators/90-maleoon910-kwin-margin) that automatically detects the active/preferred display refresh rate at session startup (from ~/.config/kwinoutputconfig.json with DRM connector fallback) and sets KWIN_DRM_OVERRIDE_SAFETY_MARGIN = clamp(round(0.36 * 1e6 / hz), 3000, 6000) (e.g. 60 Hz -> 6000 us [proven 99.74% 60 FPS], 75 Hz -> 4800 us, 100 Hz -> 3600 us, 120+ Hz -> 3000 us), while respecting user overrides and leaving KWin <= 6.3 untouched.

* Fri Dec 11 2026 maleoon910-wayland-compat contributors - 1.2.12-1
- Allow seamless coexistence with Kylin's hw-maleoon-910 package (pulled in by official linux-image-5.10.97-*-9000c .deb packages on Debian/Ubuntu/Deepin):
  - Store DEB copies of jmcp_riscv_cf.bin and maleoon_vulkan.json under /usr/share/maleoon910-wayland-compat/{firmware,vulkan}/ instead of directly claiming /vendor/firmware/jmcp_riscv_cf.bin and /etc/vulkan/icd.d/maleoon_vulkan.json, eliminating dpkg overwrite errors against hw-maleoon-910.
  - Deploy/clean those two shared paths conditionally in DEB postinst/postrm (and install.sh/uninstall.sh) only when not owned by another package such as hw-maleoon-910, preventing duplicate Vulkan ICD entries and never deleting hw-maleoon-910 files on uninstall.

* Fri Dec 11 2026 maleoon910-wayland-compat contributors - 1.2.11-1
- Revert KWin <= 6.3 SCHED_RR launcher (maleoon_kwin_rt_launcher) while keeping zero-leak LD_PRELOAD self-stripping and multi-GPU DRM driver filtering:
  - Setting SCHED_RR priority 1 on kwin_wayland before main() while dropping CAP_SYS_NICE caused all 15+ child threads (gpu-work-client, QDBusConnection, QQmlThread, etc.) to inherit SCHED_RR 1 while libGFX_hisi's gpu-work-server failed to elevate to RR 99 (EPERM), creating RT priority inversion and bringing back cursor flicker on Debian 13 (KWin 6.3.6).
  - Return KWin <= 6.3 to proven CFS (SCHED_OTHER) AMS mode via direct LD_PRELOAD=libmaleoon_kwin_drm_shim.so in 11-maleoon910-ams.conf.
  - Guard the LD_PRELOAD self-stripping constructor in libmaleoon_kwin_drm_shim.so with is_kwin_wayland() so kwin_wayland_wrapper passes LD_PRELOAD to kwin_wayland, and kwin_wayland immediately strips it before spawning Xwayland/plasma-keyboard.

* Fri Dec 11 2026 maleoon910-wayland-compat contributors - 1.2.10-1
- Harden KWin <= 6.3 Atomic Mode Setting support to zero compromises:
  - Restore full KWin realtime scheduling (SCHED_RR|SCHED_RESET_ON_FORK, priority 1) on KWin <= 6.3 via a minimal cap_sys_nice+ep hardcoded launcher (/usr/libexec/maleoon910-kwin-ams/kwin_wayland) that sets RT scheduling and execv()s /usr/bin/kwin_wayland with AT_SECURE=0, CapEff=0, and libmaleoon_kwin_drm_shim.so preloaded (working around Kirin 9000C 5.10 kernel rejecting unprivileged RLIMIT_RTPRIO).
  - Self-strip libmaleoon_kwin_drm_shim.so from LD_PRELOAD in its library constructor so child processes spawned by kwin_wayland (Xwayland, plasma-keyboard, etc.) never inherit it.
  - Filter drmGetCap(DRM_CAP_ADDFB2_MODIFIERS) in libmaleoon_kwin_drm_shim.so strictly to hisi/kirin DRM file descriptors via DRM_IOCTL_VERSION so secondary/external GPUs are never affected.
  - Add live SCHED_RR verification and RT launcher capability checks to maleoon910-verify.

* Fri Dec 11 2026 maleoon910-wayland-compat contributors - 1.2.9-1
- Enable full Atomic Mode Setting (AMS) on KWin <= 6.3 (e.g. Debian 13 Plasma 6.3.6), fixing legacy-KMS cursor flickering/clipping:
  - Add tiny src/maleoon_kwin_drm_shim.c (libmaleoon_kwin_drm_shim.so) that overrides drmGetCap(DRM_CAP_ADDFB2_MODIFIERS) -> 0 exclusively for kwin_wayland, letting KWin <= 6.3 take its standard non-modifier DrmPlane fallback while keeping full AMS instead of falling back to KWIN_DRM_NO_AMS=1.
  - Add /usr/bin/kwin_wayland dpkg trigger in scripts/build-deb.sh so kwin-wayland package updates automatically maintain the AMS shim on KWin <= 6.3 and cleanly restore cap_sys_nice+ep when upgraded to KWin >= 6.4.
  - Preserve fallback KWIN_DRM_NO_AMS=1 on uninstall (remove, cleared on purge) for KWin <= 6.3 so falling back to stock Mesa never black-screens.
  - KWin >= 6.4 (Fedora 45 Plasma 6.8) remains completely untouched and keeps native cap_sys_nice+ep with zero LD_PRELOAD in kwin_wayland.

* Thu Dec 10 2026 maleoon910-wayland-compat contributors - 1.2.8-1
- Real-hardware verified Debian 13 (Trixie, aarch64) + KDE Plasma 6.3.6 Wayland support:
  - Defer X server processes (X, Xorg, Xorg.bin, Xwayland, Xephyr, Xvfb, Xnest) back to Mesa in hisi-dpu_gbm.so and libEGL_maleoon910.so.0 (overridable via MALEOON_ALLOW_XSERVER=1) so upstream Xorg glamor cleanly rejects llvmpipe and falls back to ShadowFB instead of aborting with "modeset(0): Failed to create pixmap / failed to create screen resources" (fixing SDDM/LightDM/GDM on X11 and Xwayland across distros).
  - Harden EGL_NONE native display filtering in libEGL_maleoon910.so.0 against foreign X11/XCB Display* pointers and route EGL_PLATFORM_DEVICE_EXT cleanly to GBM.
  - Wrap eglQueryDmaBufFormatsEXT and eglQueryDmaBufModifiersEXT in libEGL_maleoon910.so.0 to fix libGFX_hisi.so.0.8.0 never writing *num_modifiers when modifiers != NULL and omitting DRM_FORMAT_MOD_LINEAR (0x0) from RGB/RGBA formats.
  - Auto-enable KWIN_DRM_NO_AMS=1 on KWin <= 6.3 (where DrmPlane::init() ignores KWIN_DRM_USE_MODIFIERS=0 and parses Kirin 9000C's 0-modifier IN_FORMATS blob into an empty format map), while keeping Atomic Mode Setting on KWin >= 6.4 (e.g. Fedora 45).
- Add scripts/build-deb.sh to build a local arm64 .deb package (recommended install method for Debian/Ubuntu) with dpkg flatpak trigger and KWin <= 6.3 auto-detection.
- Fix scripts/install.sh and spec file using cp -a --no-preserve=ownership so /etc/* system directories always retain root:root ownership.

* Thu Dec 10 2026 maleoon910-wayland-compat contributors - 1.2.7-1
- Fix critical packaging bug: .gitignore pattern "*.so.*" accidentally ignored config/ld.so.conf.d/99-maleoon910.conf, causing install.sh and build-rpm.sh on fresh git clones to fail halfway through installation.
- Add pre-flight completeness check in scripts/install.sh so missing repository files abort cleanly before modifying the target root.
- Preserve KWIN_DRM_USE_MODIFIERS=0 by default in scripts/uninstall.sh (add --purge to remove it) so falling back to stock Mesa on Kirin 9000C hisi-dpu does not black-screen KDE Plasma 6 Wayland.

* Thu Dec 10 2026 maleoon910-wayland-compat contributors - 1.2.6-1
- Fix critical self-deadlock on Wayland clients (causing black screen with only mouse cursor at plasma-login): modern libwayland-client implements wl_proxy_marshal_array* as PLT wrappers around wl_proxy_marshal_array_flags(), so calling real wl_proxy_marshal_array while holding xdg_lock re-entered our interposed wl_proxy_marshal_array_flags() on the same thread. Dispatch directly to real wl_proxy_marshal_array_flags() and add a per-thread re-entrancy guard (g_in_bridge_marshal).

* Thu Dec 10 2026 maleoon910-wayland-compat contributors - 1.2.5-1
- Harden xdg_surface configure guard in libmaleoon_wl_bridge.so against real-world KDE Plasma popup/notification crashes (e.g. NetworkManager switch):
  - Key tracking tables by Wayland object identity (wl_display*, wl_proxy_get_id) instead of raw wl_proxy* pointers so Qt6 wl_proxy_create_wrapper() proxies are always matched.
  - Transition configured=1 strictly on xdg_surface.ack_configure (matching KWin 6 configureAcknowledged and wlroots) and stop wrapping xdg_surface listeners.
  - Track per-wl_surface committed/pending buffer state: reset configured=0 on NULL-buffer unmap commits, and automatically inject wl_surface.attach(NULL, 0, 0) before an unconfigured initial commit if a stale async frame remained attached.
  - Unify interception across all 8 wl_proxy_marshal* entry points with atomic xdg_lock serialization between state updates and wire writes.
  - Wrap wl_display_dispatch, wl_display_dispatch_pending, and wl_display_dispatch*_timeout with default-queue normalization so synthetic wl_buffer.release never starves on either custom or default queues.
  - Replace fixed 512-entry tables with compact dynamically growing arrays (128 -> 65536) with swap-remove, debug overflow warnings, and per-display purge on wl_display_disconnect().
- Add org.kde.plasma.keyboard.desktop bare Exec= check to maleoon910-verify and document KWin drop-in PATH override behavior.

* Wed Dec 09 2026 maleoon910-wayland-compat contributors - 1.2.4-1
- Add Wayland xdg_surface configure state guard in libmaleoon_wl_bridge.so: prevent libGFX_hisi's async background swap thread from attaching a stale wl_buffer onto an unconfigured xdg_surface (root cause of repeated plasmashell crashes with "xdg_surface: error 3: attached a buffer before configure event"), safely reclaiming dropped wl_buffers on their owning wl_event_queue.
- Guard wl_proxy_unref() teardown against post-disconnect destruction when no live wl_displays remain.

* Wed Dec 09 2026 maleoon910-wayland-compat contributors - 1.2.3-1
- Replace fragile ExecStart= override in plasma-login-kwin_wayland drop-in with PATH-based /usr/libexec/maleoon910-bin/plasma-keyboard wrapper on both login and user KWin Wayland sessions, covering virtual keyboard in user sessions too while staying decoupled from upstream ExecStart changes.
- Add --no-global-override and --app <app-id> per-app override support plus check-fresh subcommand to /usr/libexec/maleoon910-sync-flatpak-gl.
- Remove ConditionPathExists=!/.../flatpak-gl.stamp from maleoon910-flatpak-gl.service so manual host blob updates are detected and re-synced automatically on next boot; add Flatpak freshness check to maleoon910-verify.
- Parameterize LIBDIR across Makefile, C plugins (-DMALEOON_DIR/-DMALEOON_SHIM_DIR), install.sh, uninstall.sh, sync-flatpak-gl.sh, verify.sh, and env/wrapper scripts to support both /usr/lib64 and /usr/lib/aarch64-linux-gnu multiarch layouts.

* Tue Dec 08 2026 maleoon910-wayland-compat contributors - 1.2.2-1
- Fix Plasma Login Manager virtual keyboard (plasma-keyboard) crashing 5x on boot with EGL_NOT_INITIALIZED (0x3001) and filling /var/lib/systemd/coredump: because kwin_wayland carries cap_sys_nice=ep (AT_SECURE=1), glibc strips LD_PRELOAD before KWin spawns --inputmethod; ship /usr/libexec/maleoon910-plasma-keyboard wrapper and point plasma-login-kwin_wayland.service drop-in to it.

* Tue Dec 08 2026 maleoon910-wayland-compat contributors - 1.2.1-1
- Fix blank/black window in Chromium/Electron Ozone Wayland apps (such as Antigravity and VS Code): work around libGFX_hisi's gbm_bo_import(GBM_BO_IMPORT_FD_MODIFIER) rejecting modifier == 0 ("modifier is 0") by falling back to GBM_BO_IMPORT_FD for single-plane linear/invalid-modifier buffers in hisi-dpu_gbm.so.
- Fix devices=all regex in maleoon910-verify and preserve unchanged Flatpak GL stamp during offline RPM upgrades.

* Tue Dec 08 2026 maleoon910-wayland-compat contributors - 1.2.0-1
- Add NVIDIA-style standard Flatpak GL extension support (runtime/org.freedesktop.Platform.GL.host/aarch64/1.4), automatically mounted by upstream Flatpak with zero FLATPAK_GL_DRIVERS overrides.
- Add dual-mode dlopen fallback and $ORIGIN/$ORIGIN/.. RPATH to libEGL_maleoon910.so.0 and hisi-dpu_gbm.so so identical plugin binaries work both on host Fedora and inside Flatpak sandboxes.
- Ship /usr/libexec/maleoon910-sync-flatpak-gl and maleoon910-flatpak-gl.service: RPM %posttrans and %filetriggerin -- /usr/bin/flatpak automatically sync the Flatpak GL extension and system-wide flatpak override (--device=all and LD_PRELOAD bridge), while offline/chroot installs defer cleanly to first boot and %preun removes everything cleanly on uninstall.
- Add Flatpak GL extension and global override checks to maleoon910-verify.
* Tue Dec 08 2026 maleoon910-wayland-compat contributors - 1.1.0-1
- Replace LD_LIBRARY_PATH EGL/GLES/GBM/wayland-egl shadowing with native GLVND EGL Vendor ICD (/usr/lib64/libEGL_maleoon910.so.0 + /usr/share/glvnd/egl_vendor.d/10_maleoon910.json) and native Mesa GBM backend plugin (/usr/lib64/gbm/hisi-dpu_gbm.so).
- Completely eliminate LD_LIBRARY_PATH across the entire desktop stack (including kwin_wayland and Plasma Login Manager) and restore stock kwin_wayland cap_sys_nice+ep.
- Fix Firefox gfxtest teardown UAF in libmaleoon_wl_bridge.so (LIFO atexit guard + RTLD_NODELETE) and GL_VERSION dotted driver suffix so unmodified stock Firefox gets hardware WebRender + WebGL 1/2 out of the box.
- Eliminate QTWEBENGINE_CHROMIUM_FLAGS=--disable-gpu-compositing: QtWebEngine 6.11 now runs full hardware GPU compositing and WebGL 1/2 via native hisi-dpu_gbm.so + GLVND.
- Seamlessly route X11/Xwayland/Surfaceless EGL and GLX clients to system Mesa (50_mesa.json / llvmpipe OpenGL 4.6) while keeping XWAYLAND_NO_GLAMOR=1 for corruption-free 24-bit X11 windows.

* Tue Dec 08 2026 maleoon910-wayland-compat contributors - 1.0.2-1
- Implement missing GBM 21+ symbols in maleoon_gbm_shim.c (gbm_bo_get_bpp, gbm_device_get_format_modifier_plane_count, gbm_surface_create_with_modifiers2), reaching 100% symbol coverage against Fedora 45 libgbm/libEGL/libwayland-egl.
- Set QTWEBENGINE_CHROMIUM_FLAGS=--disable-gpu-compositing in Plasma Wayland env to prevent QtWebEngine white screens.
- Add read-only self-check CLI (/usr/bin/maleoon910-verify) and symbol gap auditor (scripts/audit-symbols.sh).

* Mon Dec 07 2026 maleoon910-wayland-compat contributors - 1.0.1-1
- Reject EGL_CONTEXT_OPENGL_PROFILE_MASK (0x30FD) in eglCreateContext fallback so Desktop GL probes are never silently given a GLES context.
- Set XWAYLAND_NO_GLAMOR=1 in KWin Wayland drop-ins to prevent 24-bit XR24 HEBC tile/color corruption and buffer errors in X11/Xwayland apps.
- Add Plasma Login Manager (plasmalogin) hardware acceleration drop-ins and renderD* udev permissions.

* Mon Dec 07 2026 maleoon910-wayland-compat contributors - 1.0.0-1
- Initial release with local blob extraction, full C shim sources, and kwin_wayland upgrade trigger.
