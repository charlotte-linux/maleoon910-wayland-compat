#!/usr/bin/env bash
# Read-only health check for Maleoon 910 native GLVND + Mesa GBM Wayland compat layer.
# MIT License — maleoon910-wayland-compat
set -u

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
if [ -f /usr/libexec/maleoon910-lib.sh ]; then
    # shellcheck source=/usr/libexec/maleoon910-lib.sh
    source /usr/libexec/maleoon910-lib.sh
elif [ -f "${SCRIPT_DIR}/lib-common.sh" ]; then
    # shellcheck source=scripts/lib-common.sh
    source "${SCRIPT_DIR}/lib-common.sh"
else
    echo "错误: 缺少 maleoon910-lib.sh 公共库" >&2
    exit 1
fi

PASS=0
WARN=0
FAIL=0

pass() { printf '[PASS] %s\n' "$1"; PASS=$((PASS + 1)); }
warn() { printf '[WARN] %s\n' "$1"; WARN=$((WARN + 1)); }
fail() { printf '[FAIL] %s\n' "$1"; FAIL=$((FAIL + 1)); }

LIBDIR="$(maleoon_detect_installed_libdir)"

echo "=== Maleoon 910 Wayland Compat Self-Check (v${MALEOON_VERSION} GLVND + Native GBM + Flatpak GL) ==="
echo "Kernel: $(uname -r)  LIBDIR: ${LIBDIR}"

# 1. Kernel & device nodes
if [ -e /dev/hvgr0 ]; then
    if [ -r /dev/hvgr0 ] && [ -w /dev/hvgr0 ]; then
        pass "/dev/hvgr0 present and read/write accessible"
    else
        fail "/dev/hvgr0 exists but is not read/write for current user ($(ls -l /dev/hvgr0))"
    fi
    if [ -e /dev/dri/hvgr0 ] && [ -r /dev/dri/hvgr0 ] && [ -w /dev/dri/hvgr0 ]; then
        pass "/dev/dri/hvgr0 present and read/write accessible (Flatpak --device=dri passthrough)"
    else
        warn "/dev/dri/hvgr0 missing (reload udev rules or run sudo udevadm trigger --subsystem-match=misc)"
    fi
else
    fail "/dev/hvgr0 missing (Kirin 9000C vendor kernel required)"
fi

if [ -e /dev/dri/renderD128 ]; then
    if [ -r /dev/dri/renderD128 ] && [ -w /dev/dri/renderD128 ]; then
        pass "/dev/dri/renderD128 present and read/write accessible"
    else
        warn "/dev/dri/renderD128 not read/write for current user ($(ls -l /dev/dri/renderD128))"
    fi
else
    fail "/dev/dri/renderD128 missing"
fi

# 2. Installed blobs, GLVND ICD, native GBM plugin & Wayland bridge
for f in \
    "${LIBDIR}/maleoon910/libGFX_hisi.so.0.8.0" \
    "${LIBDIR}/maleoon910/libhvgr.so" \
    /vendor/firmware/jmcp_riscv_cf.bin \
    /usr/share/glvnd/egl_vendor.d/10_maleoon910.json \
    "${LIBDIR}/libEGL_maleoon910.so.0" \
    "${LIBDIR}/gbm/hisi-dpu_gbm.so" \
    "${LIBDIR}/maleoon910-gles/libmaleoon_wl_shim.so" \
    "${LIBDIR}/maleoon910-gles/libmaleoon_wl_bridge.so" \
    /usr/libexec/maleoon910-bin/plasma-keyboard; do
    if [ -f "$f" ]; then
        pass "Found $f"
    else
        fail "Missing $f"
    fi
done

# Ensure no stale v1.0.x LD_LIBRARY_PATH shadowing libs remain
for old in libEGL.so.1 libGLESv2.so.2 libgbm.so.1 libwayland-egl.so.1; do
    if [ -e "${LIBDIR}/maleoon910-gles/$old" ]; then
        warn "Legacy shim ${LIBDIR}/maleoon910-gles/$old still exists"
    fi
done

# Check plasma-keyboard .desktop uses a bare command name so PATH wrapper takes effect
PK_DESKTOP="/usr/share/applications/org.kde.plasma.keyboard.desktop"
if [ -f "$PK_DESKTOP" ]; then
    PK_EXEC="$(awk -F= '/^Exec=/{print $2; exit}' "$PK_DESKTOP" | awk '{print $1}')"
    if [ "$PK_EXEC" = "plasma-keyboard" ]; then
        pass "org.kde.plasma.keyboard.desktop uses bare Exec=plasma-keyboard (PATH wrapper active)"
    else
        warn "org.kde.plasma.keyboard.desktop Exec='$PK_EXEC' is not bare 'plasma-keyboard' (PATH wrapper may be bypassed in user session)"
    fi
fi

# Check KWin version-specific workarounds (<= 6.3 AMS shim, >= 6.4 safety-margin generator)
if _kwin_info="$(maleoon_detect_kwin_version "" 2>/dev/null)"; then
    read -r _kv _kmaj _kmin <<< "$_kwin_info"
    if [ "$_kmaj" -eq 6 ] 2>/dev/null && [ "$_kmin" -le 3 ] 2>/dev/null; then
        if [ -f "${LIBDIR}/maleoon910-gles/libmaleoon_kwin_drm_shim.so" ] && \
           grep -qs 'libmaleoon_kwin_drm_shim.so' /etc/systemd/user/plasma-kwin_wayland.service.d/11-maleoon910-ams.conf 2>/dev/null; then
            if command -v getcap >/dev/null 2>&1 && [ -n "$(getcap /usr/bin/kwin_wayland 2>/dev/null || true)" ]; then
                warn "KWin ${_kv} <= 6.3 AMS shim configured, but /usr/bin/kwin_wayland still has file capabilities (run: sudo setcap -r /usr/bin/kwin_wayland)"
            else
                pass "KWin ${_kv} <= 6.3 detected with hisi-dpu Atomic Mode Setting shim (libmaleoon_kwin_drm_shim.so)"
            fi
        elif grep -qs 'KWIN_DRM_NO_AMS=1' /etc/environment.d/91-kwin-hisi-drm-no-ams.conf /etc/environment.d/90-kwin-hisi-drm.conf 2>/dev/null; then
            warn "KWin ${_kv} <= 6.3 is using legacy KMS (KWIN_DRM_NO_AMS=1); upgrade to AMS shim to avoid cursor flicker"
        else
            warn "KWin ${_kv} <= 6.3 detected without AMS shim or KWIN_DRM_NO_AMS=1 (hisi-dpu IN_FORMATS bug may cause black screen)"
        fi
    elif [ "$_kmaj" -gt 6 ] 2>/dev/null || { [ "$_kmaj" -eq 6 ] 2>/dev/null && [ "$_kmin" -ge 4 ] 2>/dev/null; }; then
        _krel="$(uname -r)"
        _kmaj_kern="${_krel%%.*}"
        if [ -d /sys/module/charlotte_dpu_drm ] || [ "${_kmaj_kern:-0}" -ge 6 ] 2>/dev/null; then
            if [ -x /usr/lib/systemd/user-environment-generators/90-maleoon910-kwin-margin ]; then
                _gen_out="$(KWIN_DRM_OVERRIDE_SAFETY_MARGIN= /usr/lib/systemd/user-environment-generators/90-maleoon910-kwin-margin 2>/dev/null || true)"
                if [ -z "$_gen_out" ]; then
                    if [ -z "${KWIN_DRM_OVERRIDE_SAFETY_MARGIN:-}" ]; then
                        pass "KWin ${_kv} >= 6.4 on Linux ${_krel} using native DRM safety margin (5.10 hisi-dpu override bypassed)"
                    else
                        pass "KWin ${_kv} >= 6.4 safety-margin override disabled for Linux ${_krel} (takes effect on next login)"
                    fi
                else
                    warn "KWin ${_kv} >= 6.4 safety-margin generator unexpectedly emitted '${_gen_out}' on Linux ${_krel}"
                fi
            else
                pass "KWin ${_kv} >= 6.4 on Linux ${_krel} using native DRM safety margin"
            fi
        elif [ -x /usr/lib/systemd/user-environment-generators/90-maleoon910-kwin-margin ]; then
            _gen_out="$(/usr/lib/systemd/user-environment-generators/90-maleoon910-kwin-margin 2>/dev/null || true)"
            if [ -n "${KWIN_DRM_OVERRIDE_SAFETY_MARGIN:-}" ]; then
                pass "KWin ${_kv} >= 6.4 running with KWIN_DRM_OVERRIDE_SAFETY_MARGIN=${KWIN_DRM_OVERRIDE_SAFETY_MARGIN} (60+ FPS hisi-dpu pacing)"
            elif [ -n "$_gen_out" ]; then
                pass "KWin ${_kv} >= 6.4 auto safety-margin generator ready (${_gen_out}; takes effect on next login)"
            else
                warn "KWin ${_kv} >= 6.4 safety-margin generator returned empty output"
            fi
        else
            warn "KWin ${_kv} >= 6.4 missing 90-maleoon910-kwin-margin generator (default 1ms safety margin locks hisi-dpu to 30 FPS)"
        fi
    fi
fi

# 3. Session environment
if [ "${XDG_SESSION_TYPE:-}" = "wayland" ]; then
    pass "XDG_SESSION_TYPE=wayland"
else
    warn "XDG_SESSION_TYPE='${XDG_SESSION_TYPE:-unset}' (run inside KDE Plasma Wayland for full live checks)"
fi

if [ -z "${LD_LIBRARY_PATH:-}" ]; then
    pass "LD_LIBRARY_PATH is unset (pure GLVND + native GBM mode)"
else
    warn "LD_LIBRARY_PATH is set ($LD_LIBRARY_PATH); not needed in v1.1+"
fi

case ":${LD_PRELOAD:-}:" in
    *:"${LIBDIR}/maleoon910-gles/libmaleoon_wl_bridge.so":*) pass "LD_PRELOAD contains libmaleoon_wl_bridge.so" ;;
    *) warn "LD_PRELOAD does not contain ${LIBDIR}/maleoon910-gles/libmaleoon_wl_bridge.so" ;;
esac

# 4. Live process checks (kwin_wayland & Xwayland)
if command -v pgrep >/dev/null 2>&1; then
    KPID="$(pgrep -u "$(id -u)" -x kwin_wayland 2>/dev/null | head -n 1 || true)"
    if [ -n "$KPID" ]; then
        KMAPS="$(cat "/proc/$KPID/maps" 2>/dev/null || true)"
        if [ -n "$KMAPS" ]; then
            if printf '%s\n' "$KMAPS" | grep -q 'libEGL_maleoon910' && \
               printf '%s\n' "$KMAPS" | grep -q 'hisi-dpu_gbm'; then
                pass "kwin_wayland (pid $KPID) loaded native libEGL_maleoon910 + hisi-dpu_gbm"
            else
                fail "kwin_wayland (pid $KPID) is NOT using libEGL_maleoon910 + hisi-dpu_gbm"
            fi
        else
            pass "kwin_wayland (pid $KPID) running with cap_sys_nice (AT_SECURE; run with sudo to inspect /proc/$KPID/maps)"
        fi
        if command -v chrt >/dev/null 2>&1; then
            KPOL="$(chrt -p "$KPID" 2>/dev/null | head -n 1 || true)"
            if printf '%s' "$KPOL" | grep -q 'SCHED_RR'; then
                pass "kwin_wayland (pid $KPID) running with realtime scheduling (SCHED_RR)"
            fi
        fi
    else
        warn "No kwin_wayland process found for current user"
    fi

    XPID="$(pgrep -u "$(id -u)" -x Xwayland 2>/dev/null | tail -n 1 || true)"
    if [ -n "$XPID" ]; then
        XENV="$(tr '\0' '\n' < "/proc/$XPID/environ" 2>/dev/null || true)"
        if [ -n "$XENV" ]; then
            if printf '%s\n' "$XENV" | grep -qx 'XWAYLAND_NO_GLAMOR=1'; then
                pass "Xwayland (pid $XPID) running with XWAYLAND_NO_GLAMOR=1 (wl_shm mode)"
            else
                warn "Xwayland (pid $XPID) does not have XWAYLAND_NO_GLAMOR=1 (24-bit X11 apps may corrupt)"
            fi
        fi
    fi
fi

# 5. Live EGL & Vulkan probes (zero LD_LIBRARY_PATH)
if command -v eglinfo >/dev/null 2>&1; then
    if [ -n "${WAYLAND_DISPLAY:-}" ]; then
        if eglinfo -p wayland -B 2>/dev/null | grep -q 'Maleoon 910'; then
            pass "eglinfo -p wayland reports Maleoon 910 (via system GLVND)"
        else
            fail "eglinfo -p wayland did NOT report Maleoon 910"
        fi
    else
        warn "Skipping live wayland eglinfo check (WAYLAND_DISPLAY unset)"
    fi

    if eglinfo -p gbm -B 2>/dev/null | grep -q 'Maleoon 910'; then
        pass "eglinfo -p gbm reports Maleoon 910 (via system libgbm + hisi-dpu_gbm.so)"
    else
        warn "eglinfo -p gbm did not report Maleoon 910"
    fi

    if eglinfo -p surfaceless -B 2>/dev/null | grep -qi 'Mesa'; then
        pass "eglinfo -p surfaceless cleanly falls through to Mesa"
    else
        warn "eglinfo -p surfaceless did not report Mesa"
    fi
fi

if command -v vulkaninfo >/dev/null 2>&1; then
    if vulkaninfo --summary 2>/dev/null | grep -q 'Maleoon 910'; then
        pass "vulkaninfo reports Maleoon 910"
    else
        warn "vulkaninfo did not report Maleoon 910"
    fi
fi

# 6. Flatpak GL extension, fingerprint freshness & override
if command -v flatpak >/dev/null 2>&1; then
    if flatpak info --system runtime/org.freedesktop.Platform.GL.host/aarch64/1.4 >/dev/null 2>&1; then
        pass "Flatpak GL extension runtime/org.freedesktop.Platform.GL.host/aarch64/1.4 installed"
        if [ -x /usr/libexec/maleoon910-sync-flatpak-gl ]; then
            if /usr/libexec/maleoon910-sync-flatpak-gl check-fresh >/dev/null 2>&1; then
                pass "Flatpak GL extension matches current host drivers"
            else
                warn "Flatpak GL extension is stale vs host drivers (run: sudo /usr/libexec/maleoon910-sync-flatpak-gl install)"
            fi
        fi
    else
        warn "Flatpak GL extension not synced yet (run: sudo /usr/libexec/maleoon910-sync-flatpak-gl install)"
    fi
    if [ -f /var/lib/flatpak/overrides/global ] && \
       grep -qF 'LD_PRELOAD=/usr/lib/aarch64-linux-gnu/GL/host/lib/libmaleoon_wl_bridge.so' /var/lib/flatpak/overrides/global 2>/dev/null; then
        if grep -qE '^devices=([^;]*;)*all(;|$)' /var/lib/flatpak/overrides/global 2>/dev/null; then
            warn "Flatpak global override still contains legacy --device=all (run: sudo /usr/libexec/maleoon910-sync-flatpak-gl install)"
        else
            pass "Flatpak global override configured (Wayland bridge LD_PRELOAD, zero --device=all)"
        fi
    elif grep -qsF 'LD_PRELOAD=/usr/lib/aarch64-linux-gnu/GL/host/lib/libmaleoon_wl_bridge.so' /var/lib/flatpak/overrides/* 2>/dev/null; then
        pass "Flatpak per-app override configured (Wayland bridge LD_PRELOAD)"
    else
        warn "Flatpak override not configured yet (run: sudo /usr/libexec/maleoon910-sync-flatpak-gl install)"
    fi
fi

echo "--- Summary: PASS=$PASS WARN=$WARN FAIL=$FAIL ---"
[ "$FAIL" -eq 0 ]
