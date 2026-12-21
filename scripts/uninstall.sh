#!/usr/bin/env bash
set -euo pipefail

if [ "$(id -u)" -ne 0 ]; then
    echo "请使用 root 或 sudo 运行: sudo $0 [--target /] [--libdir <dir>]" >&2
    exit 1
fi

REPO_DIR="$(cd "$(dirname "$0")/.." && pwd)"
# shellcheck source=scripts/lib-common.sh
source "$REPO_DIR/scripts/lib-common.sh"

TARGET="/"
LIBDIR=""
PURGE=0
while [ $# -gt 0 ]; do
    case "$1" in
        --target) TARGET="$2"; shift 2 ;;
        --libdir) LIBDIR="$2"; shift 2 ;;
        --purge) PURGE=1; shift ;;
        -h|--help)
            echo "用法: sudo $0 [--target <root>] [--libdir <dir>] [--purge]"
            echo "  --purge  同时移除 KWIN_DRM_USE_MODIFIERS=0（默认在麒麟 hisi-dpu 平台保留，防止退回开源 Mesa 后 KWin 6 Wayland 黑屏）"
            exit 0
            ;;
        *) echo "未知参数: $1" >&2; exit 1 ;;
    esac
done
TARGET="${TARGET%/}"

LIBDIRS=()
if [ -n "$LIBDIR" ]; then
    LIBDIRS=("${LIBDIR%/}")
else
    LIBDIRS=(/usr/lib64 /usr/lib/aarch64-linux-gnu /usr/lib)
fi

echo "[1/3] 卸载 Flatpak GL 扩展并移除 GLVND / GBM / Vulkan 插件与会话配置..."
if [ -z "$TARGET" ] && [ -x /usr/libexec/maleoon910-sync-flatpak-gl ]; then
    /usr/libexec/maleoon910-sync-flatpak-gl uninstall --rpm-hook || true
elif [ -n "$TARGET" ] && [ -x "${TARGET}/usr/libexec/maleoon910-sync-flatpak-gl" ]; then
    chroot "$TARGET" /usr/libexec/maleoon910-sync-flatpak-gl uninstall --rpm-hook 2>/dev/null || true
fi

for d in "${LIBDIRS[@]}"; do
    rm -f "${TARGET}${d}/libEGL_maleoon910.so.0" "${TARGET}${d}/gbm/hisi-dpu_gbm.so"
    rm -rf "${TARGET}${d}/maleoon910-gles" "${TARGET}${d}/maleoon910"
done

maleoon_cleanup_legacy_paths "$TARGET" ""
rm -f \
    "${TARGET}/etc/systemd/system/multi-user.target.wants/maleoon910-flatpak-gl.service" \
    "${TARGET}/usr/lib/systemd/system/maleoon910-flatpak-gl.service" \
    "${TARGET}/usr/libexec/maleoon910-lib.sh" \
    "${TARGET}/usr/libexec/maleoon910-sync-flatpak-gl" \
    "${TARGET}/usr/lib/systemd/user-environment-generators/90-maleoon910-kwin-margin" \
    "${TARGET}/usr/share/glvnd/egl_vendor.d/10_maleoon910.json" \
    "${TARGET}/etc/systemd/user/plasma-kwin_wayland.service.d/11-maleoon910-no-ams.conf" \
    "${TARGET}/etc/systemd/user/plasma-kwin_wayland.service.d/11-maleoon910-ams.conf" \
    "${TARGET}/etc/udev/rules.d/99-hvgr-maleoon.rules" \
    "${TARGET}/etc/ld.so.conf.d/99-maleoon910.conf"

if [ -z "$TARGET" ]; then
    rm -f /dev/dri/hvgr* 2>/dev/null || true
fi

if ! maleoon_dpkg_owned_by_other /etc/vulkan/icd.d/maleoon_vulkan.json "$TARGET"; then
    rm -f "${TARGET}/etc/vulkan/icd.d/maleoon_vulkan.json"
fi

maleoon_restore_kwin_cap "$TARGET"

if [ "$PURGE" -eq 1 ]; then
    rm -f \
        "${TARGET}/etc/environment.d/90-kwin-hisi-drm.conf" \
        "${TARGET}/etc/environment.d/91-kwin-hisi-drm-no-ams.conf" \
        "${TARGET}/etc/profile.d/kwin-hisi-drm.sh"
else
    maleoon_write_kwin_no_ams_fallback "$TARGET" "use --purge to remove" || true
    echo "提示: 已保留 KWIN_DRM_USE_MODIFIERS=0（及 KWin <= 6.3 下的 KWIN_DRM_NO_AMS=1 回退配置），"
    echo "      避免麒麟 9000C 原厂 hisi-dpu 内核退回开源 Mesa 后 KWin 6 Wayland 黑屏（如需彻底删除请追加 --purge）。"
fi
rmdir "${TARGET}/etc/systemd/user/plasma-kwin_wayland.service.d" 2>/dev/null || true

echo "[2/3] 移除状态目录、工具脚本与 GPU 固件..."
rm -rf "${TARGET}/usr/share/maleoon910-wayland-compat" "${TARGET}/var/lib/maleoon910-wayland-compat"
rm -f "${TARGET}/usr/bin/maleoon910-verify" "${TARGET}/usr/bin/maleoon910-run"
if ! maleoon_dpkg_owned_by_other /vendor/firmware/jmcp_riscv_cf.bin "$TARGET"; then
    rm -f "${TARGET}/vendor/firmware/jmcp_riscv_cf.bin"
fi
if ! maleoon_dpkg_owned_by_other /lib/firmware/jmcp_riscv_cf.bin "$TARGET"; then
    rm -f "${TARGET}/lib/firmware/jmcp_riscv_cf.bin"
fi

echo "[3/3] 刷新动态库缓存..."
if [ -z "$TARGET" ]; then
    ldconfig
else
    chroot "$TARGET" /sbin/ldconfig 2>/dev/null || true
fi

echo "卸载完成！请重新登录或重启。"
