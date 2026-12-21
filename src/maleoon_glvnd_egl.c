/*
 * MIT License — maleoon910-wayland-compat
 *
 * Native GLVND EGL Vendor ICD (<libdir>/libEGL_maleoon910.so.0), registered via
 * /usr/share/glvnd/egl_vendor.d/10_maleoon910.json (priority ahead of 50_mesa.json).
 *
 * Features:
 *  - Integrates Huawei Maleoon 910 (libGFX_hisi.so.0.8.0) directly into system
 *    libglvnd (libEGL.so.1 / libGLESv2.so.2 / libGL.so.1 / libGLdispatch.so.0)
 *    with zero LD_LIBRARY_PATH overrides.
 *  - Handles Wayland (EGL_PLATFORM_WAYLAND_KHR) and Maleoon GBM
 *    (EGL_PLATFORM_GBM_KHR) displays, while cleanly deferring X11, XCB,
 *    Surfaceless, and foreign GBM/Device platforms to Mesa (50_mesa.json).
 *  - Transparently adapts upstream libwayland-egl.so.1 (ABI v3) wl_egl_window
 *    handles and unwraps native Mesa GBM plugin (hisi-dpu_gbm.so) handles.
 *  - Bridges EGL 1.5 entrypoints, EGL_EXT_device_query / enumeration, GLES2
 *    extension & GLSL shims, GL_VERSION dotted driver version suffix, and
 *    aarch64 glGetGraphicsResetStatus* ARB/EXT/KHR aliases.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define MALEOON_LOG_TAG "GLVND-MALEOON"
#include "maleoon_drm.h"
#include "maleoon_gbm_abi.h"
#include "maleoon_hisi_loader.h"
#include "maleoon_hvgr_sync.h"

typedef void *EGLDisplay;
typedef void *EGLConfig;
typedef void *EGLContext;
typedef void *EGLSurface;
typedef void *EGLImage;
typedef void *EGLImageKHR;
typedef void *EGLSync;
typedef void *EGLSyncKHR;
typedef void *EGLDeviceEXT;
typedef unsigned int EGLenum;
typedef unsigned int EGLBoolean;
typedef int32_t EGLint;
typedef intptr_t EGLAttrib;
typedef uint64_t EGLTime;
typedef uint64_t EGLTimeKHR;
typedef uint64_t EGLuint64KHR;
typedef unsigned char GLboolean;
typedef void (*__eglMustCastToProperFunctionPointerType)(void);

#define EGL_FALSE                       0
#define EGL_TRUE                        1
#define EGL_NO_DISPLAY                  ((EGLDisplay)0)
#define EGL_NO_CONTEXT                  ((EGLContext)0)
#define EGL_NO_SURFACE                  ((EGLSurface)0)
#define EGL_NO_IMAGE                    ((EGLImage)0)
#define EGL_NO_SYNC                     ((EGLSync)0)
#define EGL_NONE                        0x3038
#define EGL_BAD_ALLOC                   0x3003
#define EGL_BAD_ATTRIBUTE               0x3004
#define EGL_BAD_DISPLAY                 0x3008
#define EGL_BAD_PARAMETER               0x300C
#define EGL_VERSION                     0x3054
#define EGL_EXTENSIONS                  0x3055
#define EGL_SYNC_STATUS_KHR             0x30F1
#define EGL_SIGNALED_KHR                0x30F2
#define EGL_UNSIGNALED_KHR              0x30F3
#define EGL_TIMEOUT_EXPIRED_KHR         0x30F5
#define EGL_CONDITION_SATISFIED_KHR     0x30F6
#define EGL_SYNC_TYPE_KHR               0x30F7
#define EGL_SYNC_CONDITION_KHR          0x30F8
#define EGL_SYNC_FENCE_KHR              0x30F9
#define EGL_SYNC_FLUSH_COMMANDS_BIT_KHR 0x0001
#define EGL_FOREVER_KHR                 0xFFFFFFFFFFFFFFFFULL
#define EGL_SYNC_NATIVE_FENCE_ANDROID          0x3144
#define EGL_SYNC_NATIVE_FENCE_FD_ANDROID       0x3145
#define EGL_SYNC_NATIVE_FENCE_SIGNALED_ANDROID 0x3146
#define EGL_NO_NATIVE_FENCE_FD_ANDROID         (-1)
#define EGL_OPENGL_ES_API               0x30A0
#define EGL_CONTEXT_CLIENT_VERSION      0x3098
#define EGL_CONTEXT_MAJOR_VERSION       0x3098
#define EGL_CONTEXT_OPENGL_PROFILE_MASK 0x30FD
#define EGL_NATIVE_PIXMAP_KHR           0x30B0
#define EGL_PLATFORM_X11_KHR            0x31D5
#define EGL_PLATFORM_GBM_KHR            0x31D7
#define EGL_PLATFORM_WAYLAND_KHR        0x31D8
#define EGL_PLATFORM_XCB_EXT            0x31DC
#define EGL_PLATFORM_SURFACELESS_MESA   0x31DD
#define EGL_PLATFORM_DEVICE_EXT         0x313F
#define EGL_DEVICE_EXT                  0x322C
#define EGL_DRM_DEVICE_FILE_EXT         0x3233
#define EGL_DRM_RENDER_NODE_FILE_EXT    0x3377

/* libglvnd EGL Vendor ABI v0.2 (MIT-licensed NVIDIA/libglvnd libeglabi.h) */
typedef struct __EGLvendorInfoRec __EGLvendorInfo;
typedef GLboolean (*DispatchPatchLookupStubOffset)(const char *funcName, void **writePtr, const void **execPtr);

typedef struct __EGLapiExportsRec {
    void (*threadInit)(void);
    EGLenum (*getCurrentApi)(void);
    __EGLvendorInfo *(*getCurrentVendor)(void);
    EGLContext (*getCurrentContext)(void);
    EGLDisplay (*getCurrentDisplay)(void);
    EGLSurface (*getCurrentSurface)(EGLint readDraw);
    __eglMustCastToProperFunctionPointerType (*fetchDispatchEntry)(__EGLvendorInfo *dynDispatch, int index);
    void (*setEGLError)(EGLint errorCode);
    EGLBoolean (*setLastVendor)(__EGLvendorInfo *vendor);
    __EGLvendorInfo *(*getVendorFromDisplay)(EGLDisplay dpy);
    __EGLvendorInfo *(*getVendorFromDevice)(EGLDeviceEXT dev);
    EGLBoolean (*setVendorForDevice)(EGLDeviceEXT dev, __EGLvendorInfo *vendor);
} __EGLapiExports;

enum {
    __EGL_VENDOR_STRING_PLATFORM_EXTENSIONS = 0,
};

typedef struct __EGLapiImportsRec {
    EGLDisplay (*getPlatformDisplay)(EGLenum platform, void *nativeDisplay, const EGLAttrib *attrib_list);
    EGLBoolean (*getSupportsAPI)(EGLenum api);
    const char *(*getVendorString)(int name);
    void *(*getProcAddress)(const char *procName);
    void *(*getDispatchAddress)(const char *procName);
    void (*setDispatchIndex)(const char *procName, int index);
    GLboolean (*isPatchSupported)(int type, int stubSize);
    GLboolean (*initiatePatch)(int type, int stubSize, DispatchPatchLookupStubOffset lookupStubOffset);
    void (*releasePatch)(void);
    void (*patchThreadAttach)(void);
    EGLenum (*findNativeDisplayPlatform)(void *native_display);
} __EGLapiImports;

/* Upstream Wayland wl_egl_window ABI v3 (wayland-egl-backend.h) */
#define WL_EGL_WINDOW_VERSION 3
struct upstream_wl_egl_window {
    const intptr_t version;
    int width;
    int height;
    int dx;
    int dy;
    int attached_width;
    int attached_height;
    void *driver_private;
    void (*resize_callback)(struct upstream_wl_egl_window *, void *);
    void (*destroy_window_callback)(void *);
    void *surface;
};

struct hisi_egl_api {
    __eglMustCastToProperFunctionPointerType (*eglGetProcAddress)(const char *);
    EGLDisplay (*eglGetDisplay)(void *);
    EGLBoolean (*eglInitialize)(EGLDisplay, EGLint *, EGLint *);
    EGLBoolean (*eglTerminate)(EGLDisplay);
    const char *(*eglQueryString)(EGLDisplay, EGLint);
    EGLBoolean (*eglChooseConfig)(EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *);
    EGLContext (*eglCreateContext)(EGLDisplay, EGLConfig, EGLContext, const EGLint *);
    EGLBoolean (*eglBindAPI)(EGLenum);
    EGLSurface (*eglCreateWindowSurface)(EGLDisplay, EGLConfig, void *, const EGLint *);
    EGLSurface (*eglCreatePixmapSurface)(EGLDisplay, EGLConfig, void *, const EGLint *);
    EGLBoolean (*eglDestroySurface)(EGLDisplay, EGLSurface);
    EGLImageKHR (*eglCreateImageKHR)(EGLDisplay, EGLContext, EGLenum, void *, const EGLint *);
    EGLBoolean (*eglDestroyImageKHR)(EGLDisplay, EGLImageKHR);
    EGLSyncKHR (*eglCreateSyncKHR)(EGLDisplay, EGLenum, const EGLint *);
    EGLBoolean (*eglDestroySyncKHR)(EGLDisplay, EGLSyncKHR);
    EGLint (*eglClientWaitSyncKHR)(EGLDisplay, EGLSyncKHR, EGLint, EGLTimeKHR);
    EGLint (*eglWaitSyncKHR)(EGLDisplay, EGLSyncKHR, EGLint);
    EGLBoolean (*eglGetSyncAttribKHR)(EGLDisplay, EGLSyncKHR, EGLint, EGLint *);
    EGLBoolean (*eglMakeCurrent)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
    EGLBoolean (*eglSwapBuffers)(EGLDisplay, EGLSurface);
    EGLBoolean (*eglSwapBuffersWithDamageKHR)(EGLDisplay, EGLSurface, const EGLint *, EGLint);
    EGLBoolean (*eglSwapBuffersWithDamageEXT)(EGLDisplay, EGLSurface, const EGLint *, EGLint);
    EGLDisplay (*eglGetPlatformDisplayEXT)(EGLenum, void *, const EGLint *);
    EGLSurface (*eglCreatePlatformWindowSurfaceEXT)(EGLDisplay, EGLConfig, void *, const EGLint *);
    EGLBoolean (*eglQueryDmaBufFormatsEXT)(EGLDisplay, EGLint, EGLint *, EGLint *);
    EGLBoolean (*eglQueryDmaBufModifiersEXT)(EGLDisplay, EGLint, EGLint, EGLuint64KHR *, EGLBoolean *, EGLint *);
    void *(*wl_egl_window_create)(void *, int, int);
    void (*wl_egl_window_resize)(void *, int, int, int, int);
    void (*wl_egl_window_destroy)(void *);
    void *(*gbm_create_device)(int);
    void *(*gbm_bo_create)(void *, uint32_t, uint32_t, uint32_t, uint32_t);
    int (*gbm_bo_get_fd)(void *);
    void (*gbm_bo_destroy)(void *);
    const unsigned char *(*glGetString)(unsigned int);
    void (*glShaderSource)(unsigned int, int, const char *const *, const int *);
    unsigned int (*glGetGraphicsResetStatus)(void);
    void (*glFlush)(void);
    void (*glFinish)(void);
    void (*glGetIntegerv)(unsigned int, int *);
    void (*glBindFramebuffer)(unsigned int, unsigned int);
    void (*glFramebufferTexture2D)(unsigned int, unsigned int, unsigned int, unsigned int, int);
    void (*glFramebufferRenderbuffer)(unsigned int, unsigned int, unsigned int, unsigned int);
    void (*glDeleteTextures)(int, const unsigned int *);
    void (*glDeleteRenderbuffers)(int, const unsigned int *);
    void (*glDeleteFramebuffers)(int, const unsigned int *);
    void (*glTexParameteri)(unsigned int, unsigned int, int);
    void (*glEGLImageTargetTexture2DOES)(unsigned int, void *);
    void (*glEGLImageTargetRenderbufferStorageOES)(unsigned int, void *);
};

static const __EGLapiExports *g_exports = NULL;
static __EGLvendorInfo *g_vendor = NULL;
static uint32_t g_abi_minor = 0;
static char maleoon_device_obj;

static struct hisi_egl_api g_api;
static pthread_once_t g_api_once = PTHREAD_ONCE_INIT;

static void init_egl_api_once(void) {
    void *h = maleoon_hisi_handle();
    if (!h) return;
#define LOAD_SYM(field) *(void **)(&g_api.field) = dlsym(h, #field)
    LOAD_SYM(eglGetProcAddress);
    LOAD_SYM(eglGetDisplay);
    LOAD_SYM(eglInitialize);
    LOAD_SYM(eglTerminate);
    LOAD_SYM(eglQueryString);
    LOAD_SYM(eglChooseConfig);
    LOAD_SYM(eglCreateContext);
    LOAD_SYM(eglBindAPI);
    LOAD_SYM(eglCreateWindowSurface);
    LOAD_SYM(eglCreatePixmapSurface);
    LOAD_SYM(eglDestroySurface);
    LOAD_SYM(eglCreateImageKHR);
    LOAD_SYM(eglDestroyImageKHR);
    LOAD_SYM(eglCreateSyncKHR);
    LOAD_SYM(eglDestroySyncKHR);
    LOAD_SYM(eglClientWaitSyncKHR);
    LOAD_SYM(eglWaitSyncKHR);
    LOAD_SYM(eglGetSyncAttribKHR);
    LOAD_SYM(eglMakeCurrent);
    LOAD_SYM(eglSwapBuffers);
    LOAD_SYM(wl_egl_window_create);
    LOAD_SYM(wl_egl_window_resize);
    LOAD_SYM(wl_egl_window_destroy);
    LOAD_SYM(gbm_create_device);
    LOAD_SYM(gbm_bo_create);
    LOAD_SYM(gbm_bo_get_fd);
    LOAD_SYM(gbm_bo_destroy);
    LOAD_SYM(glGetString);
    LOAD_SYM(glShaderSource);
    LOAD_SYM(glGetGraphicsResetStatus);
    LOAD_SYM(glFlush);
    LOAD_SYM(glFinish);
    LOAD_SYM(glGetIntegerv);
    LOAD_SYM(glBindFramebuffer);
    LOAD_SYM(glFramebufferTexture2D);
    LOAD_SYM(glFramebufferRenderbuffer);
    LOAD_SYM(glDeleteTextures);
    LOAD_SYM(glDeleteRenderbuffers);
    LOAD_SYM(glDeleteFramebuffers);
    LOAD_SYM(glTexParameteri);
    LOAD_SYM(glEGLImageTargetTexture2DOES);
    LOAD_SYM(glEGLImageTargetRenderbufferStorageOES);
#undef LOAD_SYM

    if (g_api.eglGetProcAddress) {
#define LOAD_EXT(field) *(void **)(&g_api.field) = (void *)g_api.eglGetProcAddress(#field)
        LOAD_EXT(eglGetPlatformDisplayEXT);
        LOAD_EXT(eglCreatePlatformWindowSurfaceEXT);
        LOAD_EXT(eglQueryDmaBufFormatsEXT);
        LOAD_EXT(eglQueryDmaBufModifiersEXT);
        LOAD_EXT(eglSwapBuffersWithDamageKHR);
        LOAD_EXT(eglSwapBuffersWithDamageEXT);
        if (!g_api.glEGLImageTargetTexture2DOES) LOAD_EXT(glEGLImageTargetTexture2DOES);
        if (!g_api.glEGLImageTargetRenderbufferStorageOES) LOAD_EXT(glEGLImageTargetRenderbufferStorageOES);
#undef LOAD_EXT
    }
}

static inline const struct hisi_egl_api *egl_api(void) {
    pthread_once(&g_api_once, init_egl_api_once);
    return &g_api;
}

static EGLint *convert_attribs(const EGLAttrib *in, EGLint *buf, size_t cap) {
    if (!in) return NULL;
    size_t i = 0;
    while (in[i] != EGL_NONE && i + 2 < cap) {
        buf[i] = (EGLint)in[i];
        buf[i + 1] = (EGLint)in[i + 1];
        i += 2;
    }
    buf[i] = EGL_NONE;
    return buf;
}

/* ==================== Upstream wl_egl_window v3 -> hisi adapter ==================== */
static void hisi_wl_resize_cb(struct upstream_wl_egl_window *win, void *priv) {
    if (!win || !priv) return;
    const struct hisi_egl_api *api = egl_api();
    if (api->wl_egl_window_resize) api->wl_egl_window_resize(priv, win->width, win->height, win->dx, win->dy);
    win->attached_width = win->width;
    win->attached_height = win->height;
}

static void hisi_wl_destroy_cb(void *priv) {
    if (!priv) return;
    const struct hisi_egl_api *api = egl_api();
    if (api->wl_egl_window_destroy) api->wl_egl_window_destroy(priv);
}

static void *adapt_wl_egl_window(void *native_window) {
    if (!native_window) return NULL;
    struct upstream_wl_egl_window *w = (struct upstream_wl_egl_window *)native_window;
    if (w->version == WL_EGL_WINDOW_VERSION && w->surface != NULL &&
        w->width > 0 && w->height > 0 && w->width < 32768 && w->height < 32768) {
        if (w->driver_private && w->resize_callback == hisi_wl_resize_cb) {
            return w->driver_private;
        }
        const struct hisi_egl_api *api = egl_api();
        if (api->wl_egl_window_create) {
            void *hw = api->wl_egl_window_create(w->surface, w->width, w->height);
            if (hw) {
                w->driver_private = hw;
                w->resize_callback = hisi_wl_resize_cb;
                w->destroy_window_callback = hisi_wl_destroy_cb;
                w->attached_width = w->width;
                w->attached_height = w->height;
                if (maleoon_debug_enabled()) {
                    fprintf(stderr, "[GLVND-MALEOON] Adapted wl_egl_window %p (%dx%d) -> hisi %p\n",
                            (void *)w, w->width, w->height, hw);
                }
                return hw;
            }
        }
    }
    return native_window;
}

/* ==================== Native Mesa GBM & Wayland pointer identification ==================== */
static void *g_gbm_create_sym = NULL;
static pthread_once_t g_gbm_sym_once = PTHREAD_ONCE_INIT;

static void init_gbm_sym_once(void) {
    g_gbm_create_sym = dlsym(RTLD_DEFAULT, "gbm_create_device");
    if (!g_gbm_create_sym) {
        void *gh = dlopen("libgbm.so.1", RTLD_LAZY | RTLD_NOLOAD);
        if (gh) g_gbm_create_sym = dlsym(gh, "gbm_create_device");
    }
}

static int is_gbm_device_ptr(void *p) {
    if (!p) return 0;
    pthread_once(&g_gbm_sym_once, init_gbm_sym_once);
    return g_gbm_create_sym && (*(void **)p == g_gbm_create_sym);
}

static void *g_wl_disp_iface = NULL;
static pthread_once_t g_wl_sym_once = PTHREAD_ONCE_INIT;

static void init_wl_sym_once(void) {
    g_wl_disp_iface = dlsym(RTLD_DEFAULT, "wl_display_interface");
    if (!g_wl_disp_iface) {
        void *wh = dlopen("libwayland-client.so.0", RTLD_LAZY | RTLD_NOLOAD);
        if (wh) g_wl_disp_iface = dlsym(wh, "wl_display_interface");
    }
}

static int is_wl_display_ptr(void *p) {
    if (!p) return 0;
    pthread_once(&g_wl_sym_once, init_wl_sym_once);
    return g_wl_disp_iface && (*(void **)p == g_wl_disp_iface);
}

static void *unwrap_maleoon_gbm_device(void *native_dpy, int *is_foreign_gbm) {
    if (is_foreign_gbm) *is_foreign_gbm = 0;
    if (!native_dpy) return NULL;
    if (is_gbm_device_ptr(native_dpy)) {
        struct gbm_device *gd = (struct gbm_device *)native_dpy;
        if (gd->v0.name && strcmp(gd->v0.name, MALEOON_GBM_BACKEND_NAME) == 0) {
            struct maleoon_gbm_device *md = (struct maleoon_gbm_device *)native_dpy;
            if (md->magic == MALEOON_GBM_DEV_MAGIC && md->hisi_dev) {
                return md->hisi_dev;
            }
        }
        if (is_foreign_gbm) *is_foreign_gbm = 1;
        return NULL;
    }
    return native_dpy;
}

static void *unwrap_maleoon_gbm_surface(void *native_win) {
    if (!native_win) return NULL;
    struct gbm_surface *gs = (struct gbm_surface *)native_win;
    if (gs->gbm && is_gbm_device_ptr(gs->gbm) &&
        gs->gbm->v0.name && strcmp(gs->gbm->v0.name, MALEOON_GBM_BACKEND_NAME) == 0) {
        struct maleoon_gbm_surface *ms = (struct maleoon_gbm_surface *)native_win;
        if (ms->magic == MALEOON_GBM_SURF_MAGIC && ms->hisi_surf) {
            return ms->hisi_surf;
        }
    }
    return native_win;
}

static void *unwrap_maleoon_gbm_bo(void *buf) {
    if (!buf) return NULL;
    struct gbm_bo *gb = (struct gbm_bo *)buf;
    if (gb->gbm && is_gbm_device_ptr(gb->gbm) &&
        gb->gbm->v0.name && strcmp(gb->gbm->v0.name, MALEOON_GBM_BACKEND_NAME) == 0) {
        struct maleoon_gbm_bo *mb = (struct maleoon_gbm_bo *)buf;
        if (mb->magic == MALEOON_GBM_BO_MAGIC && mb->hisi_bo) {
            return mb->hisi_bo;
        }
    }
    return buf;
}

static void *g_default_hisi_gbm = NULL;
static pthread_once_t g_default_gbm_once = PTHREAD_ONCE_INIT;

static void init_default_hisi_gbm_once(void) {
    int fd = open(maleoon_hisi_render_node(), O_RDWR | O_CLOEXEC);
    if (fd < 0) fd = open(maleoon_hisi_card_node(), O_RDWR | O_CLOEXEC);
    if (fd >= 0) {
        const struct hisi_egl_api *api = egl_api();
        if (api->gbm_create_device) g_default_hisi_gbm = api->gbm_create_device(fd);
        if (!g_default_hisi_gbm) close(fd);
    }
}

static void *get_default_hisi_gbm_dev(void) {
    pthread_once(&g_default_gbm_once, init_default_hisi_gbm_once);
    return g_default_hisi_gbm;
}

#define MAX_DPY_MAP 32
static struct { EGLDisplay dpy; EGLenum plat; } g_dpy_plats[MAX_DPY_MAP];
static pthread_mutex_t g_dpy_plat_mu = PTHREAD_MUTEX_INITIALIZER;

static void record_dpy_platform(EGLDisplay dpy, EGLenum plat) {
    if (!dpy) return;
    pthread_mutex_lock(&g_dpy_plat_mu);
    int free_slot = -1;
    for (int i = 0; i < MAX_DPY_MAP; i++) {
        if (g_dpy_plats[i].dpy == dpy) {
            g_dpy_plats[i].plat = plat;
            pthread_mutex_unlock(&g_dpy_plat_mu);
            return;
        }
        if (g_dpy_plats[i].dpy == NULL && free_slot < 0) {
            free_slot = i;
        }
    }
    if (free_slot >= 0) {
        g_dpy_plats[free_slot].dpy = dpy;
        g_dpy_plats[free_slot].plat = plat;
    }
    pthread_mutex_unlock(&g_dpy_plat_mu);
}

static void forget_dpy_platform(EGLDisplay dpy) {
    if (!dpy) return;
    pthread_mutex_lock(&g_dpy_plat_mu);
    for (int i = 0; i < MAX_DPY_MAP; i++) {
        if (g_dpy_plats[i].dpy == dpy) {
            g_dpy_plats[i].dpy = NULL;
            g_dpy_plats[i].plat = EGL_NONE;
            break;
        }
    }
    pthread_mutex_unlock(&g_dpy_plat_mu);
}

static EGLenum lookup_dpy_platform(EGLDisplay dpy) {
    EGLenum p = EGL_NONE;
    pthread_mutex_lock(&g_dpy_plat_mu);
    for (int i = 0; i < MAX_DPY_MAP; i++) {
        if (g_dpy_plats[i].dpy == dpy) { p = g_dpy_plats[i].plat; break; }
    }
    pthread_mutex_unlock(&g_dpy_plat_mu);
    return p;
}

static void *adapt_native_window(EGLDisplay dpy, void *native_win) {
    if (!native_win) return NULL;
    if (lookup_dpy_platform(dpy) == EGL_PLATFORM_GBM_KHR) {
        return unwrap_maleoon_gbm_surface(native_win);
    }
    return adapt_wl_egl_window(native_win);
}

/* ==================== Surgical DMA-BUF FBO implicit-sync workaround ====================
 * Huawei's /dev/hvgr0 + dpu_drm kernel driver does not attach a Linux dma_resv
 * exclusive dma_fence to imported dpu_drm DMA-BUFs on glFlush(). Clients that
 * render directly into EGL_LINUX_DMA_BUF_EXT FBOs and rely on implicit sync
 * (notably Chromium / Electron / QtWebEngine GbmSurfacelessWayland) otherwise
 * hand half-rendered tile buffers to KWin, causing partial-region UI flicker.
 *
 * We track ONLY EGL_LINUX_DMA_BUF_EXT images -> bound textures/renderbuffers ->
 * FBOs (keyed per EGLContext). Read-only DMA-BUF consumers (KWin compositing,
 * PipeWire ScreenCast) and standard wl_egl_window apps never mark an FBO dirty
 * and pay zero glFinish() overhead; only glFlush() after rendering into a
 * DMA-BUF FBO upgrades to glFinish(). Set MALEOON_NO_DMABUF_SYNC=1 to disable.
 */
#define EGL_LINUX_DMA_BUF_EXT_VAL            0x3270
#define EGL_LINUX_DRM_FOURCC_EXT_VAL         0x3271
#define DRM_FORMAT_XRGB8888_VAL              0x34325258U
#define GL_VERSION_VAL                       0x1F02
#define GL_TEXTURE_2D_VAL                    0x0DE1
#define GL_TEXTURE_EXTERNAL_OES_VAL          0x8D65
#define GL_TEXTURE_BINDING_2D_VAL            0x8069
#define GL_TEXTURE_BINDING_EXTERNAL_OES_VAL  0x8D67
#define GL_TEXTURE_SWIZZLE_A_VAL             0x8E45
#define GL_ALPHA_VAL                         0x1906
#define GL_ONE_VAL                           1
#define GL_RENDERBUFFER_BINDING_VAL          0x8CA7
#define GL_FRAMEBUFFER_VAL                   0x8D40
#define GL_READ_FRAMEBUFFER_VAL              0x8CA8
#define GL_DRAW_FRAMEBUFFER_VAL              0x8CA9
#define GL_DRAW_FRAMEBUFFER_BINDING_VAL      0x8CA6
#define GL_COLOR_ATTACHMENT0_VAL             0x8CE0
#define GL_COLOR_ATTACHMENT15_VAL            0x8CEF

#define DMABUF_SET_CAP 512
#define DMABUF_SET_MASK (DMABUF_SET_CAP - 1)

struct dmabuf_u64_set {
    uint64_t keys[DMABUF_SET_CAP]; /* 0 = empty */
    size_t count;
};

static inline size_t dmabuf_hash(uint64_t k) {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    return (size_t)k & DMABUF_SET_MASK;
}

static int u64_set_has(const struct dmabuf_u64_set *s, uint64_t k) {
    if (!k || s->count == 0) return 0;
    size_t idx = dmabuf_hash(k);
    for (size_t i = 0; i < DMABUF_SET_CAP; i++) {
        uint64_t cur = s->keys[idx];
        if (cur == 0) return 0;
        if (cur == k) return 1;
        idx = (idx + 1) & DMABUF_SET_MASK;
    }
    return 0;
}

static int u64_set_insert(struct dmabuf_u64_set *s, uint64_t k) {
    if (!k) return 0;
    if (s->count >= DMABUF_SET_CAP - 16) return 0;
    size_t idx = dmabuf_hash(k);
    for (size_t i = 0; i < DMABUF_SET_CAP; i++) {
        uint64_t cur = s->keys[idx];
        if (cur == k) return 0;
        if (cur == 0) {
            s->keys[idx] = k;
            s->count++;
            return 1;
        }
        idx = (idx + 1) & DMABUF_SET_MASK;
    }
    return 0;
}

static int u64_set_remove(struct dmabuf_u64_set *s, uint64_t k) {
    if (!k || s->count == 0) return 0;
    size_t idx = dmabuf_hash(k);
    for (size_t i = 0; i < DMABUF_SET_CAP; i++) {
        uint64_t cur = s->keys[idx];
        if (cur == 0) return 0;
        if (cur == k) {
            /* Knuth backward-shift deletion (no tombstones) */
            size_t hole = idx;
            size_t scan = (hole + 1) & DMABUF_SET_MASK;
            while (s->keys[scan] != 0) {
                size_t home = dmabuf_hash(s->keys[scan]);
                if (((scan - home) & DMABUF_SET_MASK) >= ((scan - hole) & DMABUF_SET_MASK)) {
                    s->keys[hole] = s->keys[scan];
                    hole = scan;
                }
                scan = (scan + 1) & DMABUF_SET_MASK;
            }
            s->keys[hole] = 0;
            s->count--;
            return 1;
        }
        idx = (idx + 1) & DMABUF_SET_MASK;
    }
    return 0;
}

static pthread_mutex_t g_dmabuf_lock = PTHREAD_MUTEX_INITIALIZER;
static struct dmabuf_u64_set g_dmabuf_images;
static struct dmabuf_u64_set g_xr24_images;
static struct dmabuf_u64_set g_xr24_swizzled_tex;
static struct dmabuf_u64_set g_dmabuf_textures;
static struct dmabuf_u64_set g_dmabuf_rbos;
static struct dmabuf_u64_set g_dmabuf_fbos;
static int g_dmabuf_image_count = 0;
static int g_xr24_image_count = 0;
static int g_xr24_swizzled_tex_count = 0;
static int g_dmabuf_tex_count = 0;
static int g_dmabuf_rbo_count = 0;
static int g_dmabuf_fbo_count = 0;
static __thread int tls_dmabuf_fbo_bound = 0;
static __thread int tls_dmabuf_fbo_dirty = 0;
static __thread uint64_t tls_finish_seq = 0;

static int dmabuf_sync_enabled(void) {
    static int cached = -1;
    int v = __atomic_load_n(&cached, __ATOMIC_RELAXED);
    if (v < 0) {
        const char *no = getenv("MALEOON_NO_DMABUF_SYNC");
        v = (no && strcmp(no, "1") == 0) ? 0 : 1;
        __atomic_store_n(&cached, v, __ATOMIC_RELAXED);
    }
    return v;
}

static inline uint64_t dmabuf_fbo_key_for_ctx(EGLContext ctx, unsigned int fbo) {
    uint64_t c = (uint64_t)(uintptr_t)ctx;
    uint64_t k = (c << 21) ^ (c >> 11) ^ (uint64_t)fbo;
    return k ? k : 1;
}

static inline uint64_t dmabuf_fbo_key(unsigned int fbo) {
    EGLContext ctx = (g_exports && g_exports->getCurrentContext) ? g_exports->getCurrentContext() : NULL;
    return dmabuf_fbo_key_for_ctx(ctx, fbo);
}

static int dmabuf_attribs_is_xr24(const EGLint *attribs) {
    if (!attribs) return 0;
    for (int i = 0; attribs[i] != EGL_NONE && i < 64; i += 2) {
        if (attribs[i] == EGL_LINUX_DRM_FOURCC_EXT_VAL) {
            return ((uint32_t)attribs[i + 1] == DRM_FORMAT_XRGB8888_VAL);
        }
    }
    return 0;
}

static int current_ctx_supports_tex_swizzle(const struct hisi_egl_api *api) {
    if (!api->glGetString) return 0;
    const char *ver = (const char *)api->glGetString(GL_VERSION_VAL);
    return (ver && strstr(ver, "OpenGL ES 3.") != NULL);
}

static void dmabuf_track_image_create(EGLImageKHR img, int is_xr24) {
    if (!img || img == EGL_NO_IMAGE) return;
    pthread_mutex_lock(&g_dmabuf_lock);
    if (u64_set_insert(&g_dmabuf_images, (uint64_t)(uintptr_t)img)) {
        __atomic_add_fetch(&g_dmabuf_image_count, 1, __ATOMIC_RELEASE);
    }
    if (is_xr24 && u64_set_insert(&g_xr24_images, (uint64_t)(uintptr_t)img)) {
        __atomic_add_fetch(&g_xr24_image_count, 1, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&g_dmabuf_lock);
}

static void dmabuf_track_image_destroy(EGLImageKHR img) {
    if (!img || img == EGL_NO_IMAGE) return;
    if (__atomic_load_n(&g_dmabuf_image_count, __ATOMIC_ACQUIRE) == 0 &&
        __atomic_load_n(&g_xr24_image_count, __ATOMIC_ACQUIRE) == 0) {
        return;
    }
    pthread_mutex_lock(&g_dmabuf_lock);
    if (u64_set_remove(&g_dmabuf_images, (uint64_t)(uintptr_t)img)) {
        __atomic_sub_fetch(&g_dmabuf_image_count, 1, __ATOMIC_RELEASE);
    }
    if (u64_set_remove(&g_xr24_images, (uint64_t)(uintptr_t)img)) {
        __atomic_sub_fetch(&g_xr24_image_count, 1, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&g_dmabuf_lock);
}

static void m_glEGLImageTargetTexture2DOES(unsigned int target, void *image) {
    const struct hisi_egl_api *api = egl_api();
    if (api->glEGLImageTargetTexture2DOES) api->glEGLImageTargetTexture2DOES(target, image);
    if (!image || !api->glGetIntegerv) return;
    if (__atomic_load_n(&g_dmabuf_image_count, __ATOMIC_ACQUIRE) == 0 &&
        __atomic_load_n(&g_xr24_swizzled_tex_count, __ATOMIC_ACQUIRE) == 0) {
        return;
    }

    unsigned int binding_pname = 0;
    if (target == GL_TEXTURE_2D_VAL) binding_pname = GL_TEXTURE_BINDING_2D_VAL;
    else if (target == GL_TEXTURE_EXTERNAL_OES_VAL) binding_pname = GL_TEXTURE_BINDING_EXTERNAL_OES_VAL;
    else return;

    int tex = 0;
    api->glGetIntegerv(binding_pname, &tex);
    if (tex <= 0) return;

    int swizzle_action = 0; /* 1 = force GL_ONE (XR24), -1 = restore GL_ALPHA */
    pthread_mutex_lock(&g_dmabuf_lock);
    if (u64_set_has(&g_dmabuf_images, (uint64_t)(uintptr_t)image)) {
        if (u64_set_insert(&g_dmabuf_textures, (uint64_t)(unsigned int)tex)) {
            __atomic_add_fetch(&g_dmabuf_tex_count, 1, __ATOMIC_RELEASE);
        }
    } else {
        if (u64_set_remove(&g_dmabuf_textures, (uint64_t)(unsigned int)tex)) {
            __atomic_sub_fetch(&g_dmabuf_tex_count, 1, __ATOMIC_RELEASE);
        }
    }
    if (target == GL_TEXTURE_2D_VAL) {
        uint64_t tkey = dmabuf_fbo_key((unsigned int)tex);
        if (u64_set_has(&g_xr24_images, (uint64_t)(uintptr_t)image)) {
            swizzle_action = 1;
            if (u64_set_insert(&g_xr24_swizzled_tex, tkey)) {
                __atomic_add_fetch(&g_xr24_swizzled_tex_count, 1, __ATOMIC_RELEASE);
            }
        } else if (u64_set_remove(&g_xr24_swizzled_tex, tkey)) {
            __atomic_sub_fetch(&g_xr24_swizzled_tex_count, 1, __ATOMIC_RELEASE);
            swizzle_action = -1;
        }
    }
    pthread_mutex_unlock(&g_dmabuf_lock);

    /*
     * libGFX_hisi samples DRM_FORMAT_XRGB8888 (XR24) DMA-BUF EGLImages using
     * the undefined X byte as alpha (returning A=0 when X=0) instead of forcing
     * A=1.0 per EGL_EXT_image_dma_buf_import. In premultiplied-alpha compositors
     * and Qt6 Scene Graph / DropShadow, A=0 turns blending into additive src+dst
     * (2x overexposed white thumbnails with missing shadows). Force SWIZZLE_A=1
     * on GLES 3.0+ textures bound to XR24 images and restore GL_ALPHA on reuse.
     */
    if (swizzle_action != 0 && api->glTexParameteri && current_ctx_supports_tex_swizzle(api)) {
        api->glTexParameteri(GL_TEXTURE_2D_VAL, GL_TEXTURE_SWIZZLE_A_VAL,
                             swizzle_action > 0 ? GL_ONE_VAL : GL_ALPHA_VAL);
    }
}

static void m_glEGLImageTargetRenderbufferStorageOES(unsigned int target, void *image) {
    const struct hisi_egl_api *api = egl_api();
    if (api->glEGLImageTargetRenderbufferStorageOES) api->glEGLImageTargetRenderbufferStorageOES(target, image);
    if (!image || __atomic_load_n(&g_dmabuf_image_count, __ATOMIC_ACQUIRE) == 0 || !api->glGetIntegerv) return;

    int rbo = 0;
    api->glGetIntegerv(GL_RENDERBUFFER_BINDING_VAL, &rbo);
    if (rbo <= 0) return;

    pthread_mutex_lock(&g_dmabuf_lock);
    if (u64_set_has(&g_dmabuf_images, (uint64_t)(uintptr_t)image)) {
        if (u64_set_insert(&g_dmabuf_rbos, (uint64_t)(unsigned int)rbo)) {
            __atomic_add_fetch(&g_dmabuf_rbo_count, 1, __ATOMIC_RELEASE);
        }
    } else {
        if (u64_set_remove(&g_dmabuf_rbos, (uint64_t)(unsigned int)rbo)) {
            __atomic_sub_fetch(&g_dmabuf_rbo_count, 1, __ATOMIC_RELEASE);
        }
    }
    pthread_mutex_unlock(&g_dmabuf_lock);
}

static void dmabuf_update_fbo_attachment(unsigned int target, unsigned int attachment,
                                         unsigned int obj_id, int is_rbo) {
    if (target == GL_READ_FRAMEBUFFER_VAL) return;
    if (attachment < GL_COLOR_ATTACHMENT0_VAL || attachment > GL_COLOR_ATTACHMENT15_VAL) return;
    const struct hisi_egl_api *api = egl_api();
    if (!api->glGetIntegerv) return;

    int fbo = 0;
    api->glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING_VAL, &fbo);
    if (fbo <= 0) return;

    uint64_t fkey = dmabuf_fbo_key((unsigned int)fbo);
    pthread_mutex_lock(&g_dmabuf_lock);
    int is_dmabuf = 0;
    if (obj_id != 0) {
        is_dmabuf = is_rbo ? u64_set_has(&g_dmabuf_rbos, (uint64_t)obj_id)
                           : u64_set_has(&g_dmabuf_textures, (uint64_t)obj_id);
    }
    if (is_dmabuf) {
        if (u64_set_insert(&g_dmabuf_fbos, fkey)) {
            __atomic_add_fetch(&g_dmabuf_fbo_count, 1, __ATOMIC_RELEASE);
        }
        tls_dmabuf_fbo_bound = 1;
        tls_dmabuf_fbo_dirty = 1;
    } else if (attachment == GL_COLOR_ATTACHMENT0_VAL) {
        if (u64_set_remove(&g_dmabuf_fbos, fkey)) {
            __atomic_sub_fetch(&g_dmabuf_fbo_count, 1, __ATOMIC_RELEASE);
        }
        tls_dmabuf_fbo_bound = 0;
    }
    pthread_mutex_unlock(&g_dmabuf_lock);
}

static void m_glFramebufferTexture2D(unsigned int target, unsigned int attachment,
                                     unsigned int textarget, unsigned int texture, int level) {
    const struct hisi_egl_api *api = egl_api();
    if (api->glFramebufferTexture2D) {
        api->glFramebufferTexture2D(target, attachment, textarget, texture, level);
    }
    if (__atomic_load_n(&g_dmabuf_tex_count, __ATOMIC_ACQUIRE) > 0 ||
        __atomic_load_n(&g_dmabuf_fbo_count, __ATOMIC_ACQUIRE) > 0) {
        dmabuf_update_fbo_attachment(target, attachment, texture, 0);
    }
}

static void m_glFramebufferRenderbuffer(unsigned int target, unsigned int attachment,
                                        unsigned int rbotarget, unsigned int rbo) {
    const struct hisi_egl_api *api = egl_api();
    if (api->glFramebufferRenderbuffer) {
        api->glFramebufferRenderbuffer(target, attachment, rbotarget, rbo);
    }
    if (__atomic_load_n(&g_dmabuf_rbo_count, __ATOMIC_ACQUIRE) > 0 ||
        __atomic_load_n(&g_dmabuf_fbo_count, __ATOMIC_ACQUIRE) > 0) {
        dmabuf_update_fbo_attachment(target, attachment, rbo, 1);
    }
}

static void m_glBindFramebuffer(unsigned int target, unsigned int fbo) {
    const struct hisi_egl_api *api = egl_api();
    if (api->glBindFramebuffer) api->glBindFramebuffer(target, fbo);
    if (target == GL_READ_FRAMEBUFFER_VAL) return;
    if (__atomic_load_n(&g_dmabuf_fbo_count, __ATOMIC_ACQUIRE) == 0) {
        tls_dmabuf_fbo_bound = 0;
        return;
    }
    if (fbo == 0) {
        tls_dmabuf_fbo_bound = 0;
        return;
    }
    uint64_t fkey = dmabuf_fbo_key(fbo);
    pthread_mutex_lock(&g_dmabuf_lock);
    int is_dmabuf = u64_set_has(&g_dmabuf_fbos, fkey);
    pthread_mutex_unlock(&g_dmabuf_lock);
    tls_dmabuf_fbo_bound = is_dmabuf;
    if (is_dmabuf) tls_dmabuf_fbo_dirty = 1;
}

static void m_glDeleteTextures(int n, const unsigned int *textures) {
    if (n > 0 && textures &&
        (__atomic_load_n(&g_dmabuf_tex_count, __ATOMIC_ACQUIRE) > 0 ||
         __atomic_load_n(&g_xr24_swizzled_tex_count, __ATOMIC_ACQUIRE) > 0)) {
        pthread_mutex_lock(&g_dmabuf_lock);
        for (int i = 0; i < n; i++) {
            if (textures[i] != 0) {
                if (u64_set_remove(&g_dmabuf_textures, (uint64_t)textures[i])) {
                    __atomic_sub_fetch(&g_dmabuf_tex_count, 1, __ATOMIC_RELEASE);
                }
                if (u64_set_remove(&g_xr24_swizzled_tex, dmabuf_fbo_key(textures[i]))) {
                    __atomic_sub_fetch(&g_xr24_swizzled_tex_count, 1, __ATOMIC_RELEASE);
                }
            }
        }
        pthread_mutex_unlock(&g_dmabuf_lock);
    }
    const struct hisi_egl_api *api = egl_api();
    if (api->glDeleteTextures) api->glDeleteTextures(n, textures);
}

static void m_glDeleteRenderbuffers(int n, const unsigned int *rbos) {
    if (n > 0 && rbos && __atomic_load_n(&g_dmabuf_rbo_count, __ATOMIC_ACQUIRE) > 0) {
        pthread_mutex_lock(&g_dmabuf_lock);
        for (int i = 0; i < n; i++) {
            if (rbos[i] != 0 && u64_set_remove(&g_dmabuf_rbos, (uint64_t)rbos[i])) {
                __atomic_sub_fetch(&g_dmabuf_rbo_count, 1, __ATOMIC_RELEASE);
            }
        }
        pthread_mutex_unlock(&g_dmabuf_lock);
    }
    const struct hisi_egl_api *api = egl_api();
    if (api->glDeleteRenderbuffers) api->glDeleteRenderbuffers(n, rbos);
}

static void m_glDeleteFramebuffers(int n, const unsigned int *fbos) {
    if (n > 0 && fbos && __atomic_load_n(&g_dmabuf_fbo_count, __ATOMIC_ACQUIRE) > 0) {
        pthread_mutex_lock(&g_dmabuf_lock);
        for (int i = 0; i < n; i++) {
            if (fbos[i] != 0 && u64_set_remove(&g_dmabuf_fbos, dmabuf_fbo_key(fbos[i]))) {
                __atomic_sub_fetch(&g_dmabuf_fbo_count, 1, __ATOMIC_RELEASE);
            }
        }
        pthread_mutex_unlock(&g_dmabuf_lock);
    }
    const struct hisi_egl_api *api = egl_api();
    if (api->glDeleteFramebuffers) api->glDeleteFramebuffers(n, fbos);
}

static void m_glFlush(void) {
    const struct hisi_egl_api *api = egl_api();
    if (!maleoon_is_wayland_compositor() &&
        (tls_dmabuf_fbo_dirty || tls_dmabuf_fbo_bound) &&
        dmabuf_sync_enabled() && api->glFinish) {
        tls_dmabuf_fbo_dirty = 0;
        api->glFinish();
        tls_finish_seq++;
        if (maleoon_debug_enabled()) {
            static int logged = 0;
            if (__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED) == 0) {
                fprintf(stderr, "[GLVND-MALEOON] glFlush -> glFinish active for DMA-BUF FBO sync\n");
            }
        }
        return;
    }
    if (api->glFlush) api->glFlush();
}

static void m_glFinish(void) {
    tls_dmabuf_fbo_dirty = 0;
    const struct hisi_egl_api *api = egl_api();
    if (api->glFinish) {
        api->glFinish();
        tls_finish_seq++;
    }
}

static EGLBoolean m_eglMakeCurrent(EGLDisplay dpy, EGLSurface draw, EGLSurface read, EGLContext ctx) {
    const struct hisi_egl_api *api = egl_api();
    if (tls_dmabuf_fbo_dirty && dmabuf_sync_enabled() && api->glFinish) {
        tls_dmabuf_fbo_dirty = 0;
        api->glFinish();
        tls_finish_seq++;
    }
    EGLBoolean ok = api->eglMakeCurrent ? api->eglMakeCurrent(dpy, draw, read, ctx) : EGL_FALSE;
    if (ok) {
        tls_dmabuf_fbo_bound = 0;
        tls_dmabuf_fbo_dirty = 0;
        if (ctx != EGL_NO_CONTEXT &&
            __atomic_load_n(&g_dmabuf_fbo_count, __ATOMIC_ACQUIRE) > 0 &&
            api->glGetIntegerv) {
            int fbo = 0;
            api->glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING_VAL, &fbo);
            if (fbo > 0) {
                uint64_t fkey = dmabuf_fbo_key_for_ctx(ctx, (unsigned int)fbo);
                pthread_mutex_lock(&g_dmabuf_lock);
                tls_dmabuf_fbo_bound = u64_set_has(&g_dmabuf_fbos, fkey);
                pthread_mutex_unlock(&g_dmabuf_lock);
            }
        }
    }
    return ok;
}

/* ==================== EGL_ANDROID_native_fence_sync (Linux 6.0+ kernel sync_file) ==================== */
/*
 * Modern Chromium / Electron (GbmSurfacelessWayland + SkiaOutputDeviceBufferQueue)
 * skips per-frame glFlush() on single-context UI frames when EGL_ANDROID_native_fence_sync
 * is absent, handing unsynchronized DMA-BUFs to KWin. When the running kernel supports
 * DMA_BUF_IOCTL_EXPORT_SYNC_FILE (Linux 6.0+, e.g. 6.18 charlotte-dpu), we probe once at
 * startup to obtain an immutable signaled anon_inode:sync_file fd (dma_fence_get_stub())
 * and advertise EGL_ANDROID_native_fence_sync:
 *  - Export sync: wraps a real libGFX_hisi EGL_SYNC_FENCE_KHR; eglDupNativeFenceFDANDROID
 *    waits on GPU completion (EGL_SYNC_FLUSH_COMMANDS_BIT_KHR) before returning a dup of
 *    the kernel signaled sync_file fd (passes poll, SYNC_IOC_FILE_INFO, SYNC_IOC_MERGE,
 *    DMA_BUF_IOCTL_IMPORT_SYNC_FILE, and KMS IN_FENCE_FD cleanly).
 *  - Import sync: takes ownership of the caller's sync_file fd and waits via poll().
 * On Linux 5.10 (ENOTTY), the probe leaves g_signaled_sync_fd = -1 and the extension is
 * cleanly omitted (zero risk of non-sync_file fd errors in KWin/Chromium).
 */
struct maleoon_dma_buf_export_sync_file {
    uint32_t flags;
    int32_t fd;
};
#define MALEOON_DMA_BUF_SYNC_READ              (1U << 0)
#define MALEOON_DMA_BUF_IOCTL_EXPORT_SYNC_FILE _IOWR('b', 2, struct maleoon_dma_buf_export_sync_file)

#define MALEOON_NATIVE_SYNC_MAGIC 0x4D414C454F4E5359ULL /* "MALEONSY" */
#define NATIVE_SYNC_SLOTS 256

struct maleoon_native_sync {
    uint64_t magic;
    int in_use;
    int is_import;
    int fd;
    int waited;
    int has_hvgr_seq;
    pthread_t creator_tid;
    uint64_t create_finish_seq;
    uint64_t create_hvgr_seq;
    EGLSyncKHR inner;
};

static pthread_mutex_t g_nsync_lock = PTHREAD_MUTEX_INITIALIZER;
static struct maleoon_native_sync g_nsync_pool[NATIVE_SYNC_SLOTS];
static int g_signaled_sync_fd = -1;
static pthread_once_t g_sync_fd_once = PTHREAD_ONCE_INIT;

static void init_signaled_sync_fd_once(void) {
    if (!dmabuf_sync_enabled()) return;
    const struct hisi_egl_api *api = egl_api();
    if (!api->gbm_bo_create || !api->gbm_bo_get_fd || !api->gbm_bo_destroy) return;
    void *gdev = get_default_hisi_gbm_dev();
    if (!gdev) return;

    void *bo = api->gbm_bo_create(gdev, 4, 4, 0x34325241U /* AR24 */, 5U /* SCANOUT|RENDERING */);
    if (!bo) bo = api->gbm_bo_create(gdev, 4, 4, 0x34325241U, 4U /* RENDERING */);
    if (!bo) return;

    int dmabuf_fd = api->gbm_bo_get_fd(bo);
    if (dmabuf_fd >= 0) {
        struct maleoon_dma_buf_export_sync_file req = { MALEOON_DMA_BUF_SYNC_READ, -1 };
        if (ioctl(dmabuf_fd, MALEOON_DMA_BUF_IOCTL_EXPORT_SYNC_FILE, &req) == 0 && req.fd >= 0) {
            g_signaled_sync_fd = req.fd;
            if (maleoon_debug_enabled()) {
                fprintf(stderr, "[GLVND-MALEOON] Kernel sync_file export OK (fd=%d); advertising EGL_ANDROID_native_fence_sync\n",
                        req.fd);
            }
        }
        close(dmabuf_fd);
    }
    api->gbm_bo_destroy(bo);
}

static inline int native_fence_supported(void) {
    if (maleoon_hvgr_sync_supported()) return 1;
    pthread_once(&g_sync_fd_once, init_signaled_sync_fd_once);
    return g_signaled_sync_fd >= 0;
}

static struct maleoon_native_sync *nsync_from_handle_locked(EGLSyncKHR h) {
    if (!h || h == EGL_NO_SYNC) return NULL;
    uintptr_t p = (uintptr_t)h;
    uintptr_t lo = (uintptr_t)&g_nsync_pool[0];
    uintptr_t hi = (uintptr_t)&g_nsync_pool[NATIVE_SYNC_SLOTS];
    if (p < lo || p >= hi || ((p - lo) % sizeof(struct maleoon_native_sync)) != 0) return NULL;
    struct maleoon_native_sync *s = (struct maleoon_native_sync *)h;
    return (s->magic == MALEOON_NATIVE_SYNC_MAGIC && s->in_use) ? s : NULL;
}

static struct maleoon_native_sync *nsync_alloc(void) {
    pthread_mutex_lock(&g_nsync_lock);
    for (int i = 0; i < NATIVE_SYNC_SLOTS; i++) {
        if (!g_nsync_pool[i].in_use) {
            memset(&g_nsync_pool[i], 0, sizeof(g_nsync_pool[i]));
            g_nsync_pool[i].magic = MALEOON_NATIVE_SYNC_MAGIC;
            g_nsync_pool[i].in_use = 1;
            g_nsync_pool[i].fd = -1;
            pthread_mutex_unlock(&g_nsync_lock);
            return &g_nsync_pool[i];
        }
    }
    pthread_mutex_unlock(&g_nsync_lock);
    return NULL;
}

static EGLBoolean m_eglInitialize(EGLDisplay dpy, EGLint *major, EGLint *minor) {
    const struct hisi_egl_api *api = egl_api();
    if (!api->eglInitialize) return EGL_FALSE;
    EGLint maj = 0, min = 0;
    EGLBoolean ok = api->eglInitialize(dpy, &maj, &min);
    if (ok) {
        /*
         * All 10 EGL 1.5 core entry points (GetPlatformDisplay,
         * CreatePlatform{Window,Pixmap}Surface, {Create,Destroy}Image,
         * {Create,Destroy,ClientWait,Wait,GetSyncAttrib}Sync) are bridged here,
         * and libGFX_hisi natively supports EGL_KHR_create_context,
         * EGL_EXT_create_context_robustness, EGL_KHR_surfaceless_context,
         * EGL_KHR_gl_colorspace, EGL_KHR_fence_sync and EGL_KHR_wait_sync.
         * Advertise EGL 1.5 so libepoxy resolves core EGL 1.5 functions such as
         * eglWaitSync() (required by KWin 6's EGLNativeFence::waitSync() for
         * OffscreenQuickView Overview/Outline and explicit-sync DMA-BUFs).
         */
        if (maj == 1 && min == 4) min = 5;
        if (major) *major = maj;
        if (minor) *minor = min;
    }
    return ok;
}

static const char *m_eglQueryString(EGLDisplay dpy, EGLint name) {
    const struct hisi_egl_api *api = egl_api();
    const char *s = api->eglQueryString ? api->eglQueryString(dpy, name) : NULL;
    if (!s || dpy == EGL_NO_DISPLAY) return s;

    if (name == EGL_VERSION) {
        if (strncmp(s, "1.4", 3) == 0 && (s[3] == '\0' || s[3] == ' ')) {
            static pthread_mutex_t vmu = PTHREAD_MUTEX_INITIALIZER;
            static char vbuf[128] = {0};
            pthread_mutex_lock(&vmu);
            if (!vbuf[0]) {
                snprintf(vbuf, sizeof(vbuf), "1.5%s", s + 3);
            }
            pthread_mutex_unlock(&vmu);
            return vbuf;
        }
        return s;
    }

    /*
     * Advertise EGL_ANDROID_native_fence_sync to Wayland/GBM clients.
     * When kirin9000c-hvgr-dkms exposes HVGR_IOCTL_EXPORT_CQ_SYNC_FD, export
     * is truly asynchronous (zero glFinish stalls), so advertise it to Wayland
     * KMS compositors (KWin 6) as well! On older kernels without CQ sync export,
     * omit it from compositors' extension string so KWin avoids synchronous
     * main-thread stalls while still accepting imported client sync_file fds.
     */
    if (name != EGL_EXTENSIONS || !native_fence_supported()) return s;
    if (maleoon_is_wayland_compositor() && !maleoon_hvgr_sync_supported()) return s;

    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    static char *cached_src = NULL;
    static char *patched = NULL;
    pthread_mutex_lock(&mu);
    if (strstr(s, "EGL_ANDROID_native_fence_sync") == NULL) {
        if (!patched || !cached_src || strcmp(cached_src, s) != 0) {
            size_t len = strlen(s) + 40;
            char *ns = strdup(s);
            char *np = (char *)malloc(len);
            if (ns && np) {
                snprintf(np, len, "%s EGL_ANDROID_native_fence_sync", s);
                free(cached_src);
                free(patched);
                cached_src = ns;
                patched = np;
            } else {
                free(ns);
                free(np);
            }
        }
    }
    const char *ret = (patched && cached_src && strcmp(cached_src, s) == 0) ? patched : s;
    pthread_mutex_unlock(&mu);
    return ret;
}

static EGLSyncKHR m_eglCreateSyncKHR(EGLDisplay dpy, EGLenum type, const EGLint *attribs) {
    const struct hisi_egl_api *api = egl_api();
    if (type == EGL_SYNC_NATIVE_FENCE_ANDROID && native_fence_supported()) {
        int in_fd = EGL_NO_NATIVE_FENCE_FD_ANDROID;
        if (attribs) {
            for (int i = 0; attribs[i] != EGL_NONE && i < 32; i += 2) {
                if (attribs[i] == EGL_SYNC_NATIVE_FENCE_FD_ANDROID) {
                    in_fd = attribs[i + 1];
                } else {
                    if (g_exports) g_exports->setEGLError(EGL_BAD_ATTRIBUTE);
                    return EGL_NO_SYNC;
                }
            }
        }
        struct maleoon_native_sync *s = nsync_alloc();
        if (!s) {
            if (g_exports) g_exports->setEGLError(EGL_BAD_ALLOC);
            return EGL_NO_SYNC;
        }
        if (in_fd >= 0) {
            s->is_import = 1;
            s->fd = in_fd;
        } else {
            s->is_import = 0;
            s->creator_tid = pthread_self();
            s->create_finish_seq = tls_finish_seq;
            s->has_hvgr_seq = maleoon_hvgr_query_seq(&s->create_hvgr_seq);
            s->inner = api->eglCreateSyncKHR ? api->eglCreateSyncKHR(dpy, EGL_SYNC_FENCE_KHR, NULL) : EGL_NO_SYNC;
            if (!s->inner) {
                pthread_mutex_lock(&g_nsync_lock);
                s->in_use = 0;
                s->magic = 0;
                pthread_mutex_unlock(&g_nsync_lock);
                return EGL_NO_SYNC;
            }
            if (s->has_hvgr_seq && api->glFlush) {
                /* Kick libGFX_hisi's gpu-work-server asynchronously (non-blocking) */
                api->glFlush();
            }
        }
        return (EGLSyncKHR)s;
    }
    return api->eglCreateSyncKHR ? api->eglCreateSyncKHR(dpy, type, attribs) : EGL_NO_SYNC;
}

static EGLBoolean m_eglDestroySyncKHR(EGLDisplay dpy, EGLSyncKHR sync) {
    int is_ours = 0, is_import = 0, fd = -1;
    EGLSyncKHR inner = EGL_NO_SYNC;
    pthread_mutex_lock(&g_nsync_lock);
    struct maleoon_native_sync *s = nsync_from_handle_locked(sync);
    if (s) {
        is_ours = 1;
        is_import = s->is_import;
        fd = s->fd;
        inner = s->inner;
        s->in_use = 0;
        s->magic = 0;
    }
    pthread_mutex_unlock(&g_nsync_lock);
    if (is_ours) {
        const struct hisi_egl_api *api = egl_api();
        if (is_import && fd >= 0) close(fd);
        if (inner && api->eglDestroySyncKHR) api->eglDestroySyncKHR(dpy, inner);
        return EGL_TRUE;
    }
    const struct hisi_egl_api *api = egl_api();
    return api->eglDestroySyncKHR ? api->eglDestroySyncKHR(dpy, sync) : EGL_FALSE;
}

static EGLint m_eglClientWaitSyncKHR(EGLDisplay dpy, EGLSyncKHR sync, EGLint flags, EGLTimeKHR timeout) {
    int is_ours = 0, is_import = 0, fd = -1;
    EGLSyncKHR inner = EGL_NO_SYNC;
    pthread_mutex_lock(&g_nsync_lock);
    struct maleoon_native_sync *s = nsync_from_handle_locked(sync);
    if (s) {
        is_ours = 1;
        is_import = s->is_import;
        fd = s->fd;
        inner = s->inner;
    }
    pthread_mutex_unlock(&g_nsync_lock);
    if (is_ours) {
        if (is_import) {
            if (fd < 0) return EGL_CONDITION_SATISFIED_KHR;
            struct pollfd pfd = { fd, POLLIN, 0 };
            int tmo = (timeout == EGL_FOREVER_KHR) ? -1
                      : (timeout / 1000000ULL > 2147483647ULL ? 2147483647 : (int)(timeout / 1000000ULL));
            return (poll(&pfd, 1, tmo) > 0) ? EGL_CONDITION_SATISFIED_KHR : EGL_TIMEOUT_EXPIRED_KHR;
        }
        const struct hisi_egl_api *api = egl_api();
        EGLint res = (inner && api->eglClientWaitSyncKHR)
                     ? api->eglClientWaitSyncKHR(dpy, inner, flags, timeout)
                     : EGL_CONDITION_SATISFIED_KHR;
        if (res == EGL_CONDITION_SATISFIED_KHR) {
            pthread_mutex_lock(&g_nsync_lock);
            s = nsync_from_handle_locked(sync);
            if (s) s->waited = 1;
            pthread_mutex_unlock(&g_nsync_lock);
            tls_dmabuf_fbo_dirty = 0;
        }
        return res;
    }
    const struct hisi_egl_api *api = egl_api();
    return api->eglClientWaitSyncKHR ? api->eglClientWaitSyncKHR(dpy, sync, flags, timeout) : 0;
}

static EGLint m_eglWaitSyncKHR(EGLDisplay dpy, EGLSyncKHR sync, EGLint flags) {
    int is_ours = 0, is_import = 0, fd = -1;
    EGLSyncKHR inner = EGL_NO_SYNC;
    pthread_mutex_lock(&g_nsync_lock);
    struct maleoon_native_sync *s = nsync_from_handle_locked(sync);
    if (s) {
        is_ours = 1;
        is_import = s->is_import;
        fd = s->fd;
        inner = s->inner;
    }
    pthread_mutex_unlock(&g_nsync_lock);
    if (is_ours) {
        if (is_import) {
            if (fd >= 0) {
                struct pollfd pfd = { fd, POLLIN, 0 };
                poll(&pfd, 1, 5000);
            }
            return EGL_TRUE;
        }
        const struct hisi_egl_api *api = egl_api();
        return (inner && api->eglWaitSyncKHR) ? api->eglWaitSyncKHR(dpy, inner, flags) : EGL_TRUE;
    }
    const struct hisi_egl_api *api = egl_api();
    return api->eglWaitSyncKHR ? api->eglWaitSyncKHR(dpy, sync, flags) : 0;
}

static EGLBoolean m_eglGetSyncAttribKHR(EGLDisplay dpy, EGLSyncKHR sync, EGLint attribute, EGLint *value) {
    int is_ours = 0, is_import = 0, fd = -1, waited = 0;
    EGLSyncKHR inner = EGL_NO_SYNC;
    pthread_mutex_lock(&g_nsync_lock);
    struct maleoon_native_sync *s = nsync_from_handle_locked(sync);
    if (s) {
        is_ours = 1;
        is_import = s->is_import;
        fd = s->fd;
        waited = s->waited;
        inner = s->inner;
    }
    pthread_mutex_unlock(&g_nsync_lock);
    if (is_ours) {
        if (!value) {
            if (g_exports) g_exports->setEGLError(EGL_BAD_PARAMETER);
            return EGL_FALSE;
        }
        if (attribute == EGL_SYNC_TYPE_KHR) {
            *value = EGL_SYNC_NATIVE_FENCE_ANDROID;
            return EGL_TRUE;
        }
        if (attribute == EGL_SYNC_CONDITION_KHR) {
            *value = EGL_SYNC_NATIVE_FENCE_SIGNALED_ANDROID;
            return EGL_TRUE;
        }
        if (attribute == EGL_SYNC_STATUS_KHR) {
            if (is_import) {
                struct pollfd pfd = { fd, POLLIN, 0 };
                *value = (fd < 0 || poll(&pfd, 1, 0) > 0) ? EGL_SIGNALED_KHR : EGL_UNSIGNALED_KHR;
                return EGL_TRUE;
            }
            if (waited) {
                *value = EGL_SIGNALED_KHR;
                return EGL_TRUE;
            }
            const struct hisi_egl_api *api = egl_api();
            return (inner && api->eglGetSyncAttribKHR) ? api->eglGetSyncAttribKHR(dpy, inner, attribute, value) : EGL_FALSE;
        }
        if (g_exports) g_exports->setEGLError(EGL_BAD_ATTRIBUTE);
        return EGL_FALSE;
    }
    const struct hisi_egl_api *api = egl_api();
    return api->eglGetSyncAttribKHR ? api->eglGetSyncAttribKHR(dpy, sync, attribute, value) : EGL_FALSE;
}

static EGLint m_eglDupNativeFenceFDANDROID(EGLDisplay dpy, EGLSyncKHR sync) {
    int is_ours = 0, is_import = 0, fd = -1, waited = 0, has_hvgr_seq = 0;
    pthread_t creator_tid = 0;
    uint64_t create_finish_seq = 0, create_hvgr_seq = 0;
    EGLSyncKHR inner = EGL_NO_SYNC;
    pthread_mutex_lock(&g_nsync_lock);
    struct maleoon_native_sync *s = nsync_from_handle_locked(sync);
    if (s) {
        is_ours = 1;
        is_import = s->is_import;
        fd = s->fd;
        waited = s->waited;
        has_hvgr_seq = s->has_hvgr_seq;
        creator_tid = s->creator_tid;
        create_finish_seq = s->create_finish_seq;
        create_hvgr_seq = s->create_hvgr_seq;
        inner = s->inner;
    }
    pthread_mutex_unlock(&g_nsync_lock);
    if (!is_ours) {
        if (g_exports) g_exports->setEGLError(EGL_BAD_PARAMETER);
        return EGL_NO_NATIVE_FENCE_FD_ANDROID;
    }
    if (is_import) {
        return (fd >= 0) ? fcntl(fd, F_DUPFD_CLOEXEC, 0) : EGL_NO_NATIVE_FENCE_FD_ANDROID;
    }

    /* Fast path: real asynchronous kernel hvgr CQ dma_fence sync_file (zero glFinish!) */
    if (maleoon_hvgr_sync_supported()) {
        int already_finished = waited || (pthread_equal(pthread_self(), creator_tid) &&
                                          tls_finish_seq != create_finish_seq);
        if (!already_finished && inner) {
            const struct hisi_egl_api *api = egl_api();
            if (api->eglClientWaitSyncKHR &&
                api->eglClientWaitSyncKHR(dpy, inner, EGL_SYNC_FLUSH_COMMANDS_BIT_KHR, 0) ==
                    EGL_CONDITION_SATISFIED_KHR) {
                already_finished = 1;
            }
        }
        uint32_t fl = (!already_finished && has_hvgr_seq) ? HVGR_CQ_SYNC_FLAG_WAIT_SUBMIT : 0U;
        int sfd = maleoon_hvgr_export_sync_fd(fl, -1, create_hvgr_seq, NULL);
        if (sfd >= 0) {
            tls_dmabuf_fbo_dirty = 0;
            return sfd;
        }
    }

    if (!waited) {
        int already_finished = (pthread_equal(pthread_self(), creator_tid) &&
                                tls_finish_seq != create_finish_seq);
        if (!already_finished) {
            const struct hisi_egl_api *api = egl_api();
            EGLint wres = 0;
            if (inner && api->eglClientWaitSyncKHR) {
                wres = api->eglClientWaitSyncKHR(dpy, inner, EGL_SYNC_FLUSH_COMMANDS_BIT_KHR, EGL_FOREVER_KHR);
            }
            if (wres != EGL_CONDITION_SATISFIED_KHR && api->glFinish) {
                api->glFinish();
                tls_finish_seq++;
            }
        }
        pthread_mutex_lock(&g_nsync_lock);
        s = nsync_from_handle_locked(sync);
        if (s) s->waited = 1;
        pthread_mutex_unlock(&g_nsync_lock);
        tls_dmabuf_fbo_dirty = 0;
    }
    return (g_signaled_sync_fd >= 0) ? fcntl(g_signaled_sync_fd, F_DUPFD_CLOEXEC, 0) : EGL_NO_NATIVE_FENCE_FD_ANDROID;
}

/* ==================== GLES2 shims (dispatched via libGLdispatch) ==================== */
static const unsigned char *m_glGetString(unsigned int name) {
    const struct hisi_egl_api *api = egl_api();
    const unsigned char *s = api->glGetString ? api->glGetString(name) : NULL;
    if (!s) return NULL;

    if (name == 0x1F02 /* GL_VERSION */) {
        static pthread_mutex_t vmu = PTHREAD_MUTEX_INITIALIZER;
        static char vbuf[128] = {0};
        pthread_mutex_lock(&vmu);
        if (!vbuf[0]) {
            const char *orig = (const char *)s;
            if (strstr(orig, "0.8.0") == NULL) {
                snprintf(vbuf, sizeof(vbuf), "%s (Maleoon 0.8.0)", orig);
            } else {
                snprintf(vbuf, sizeof(vbuf), "%s", orig);
            }
        }
        pthread_mutex_unlock(&vmu);
        return (const unsigned char *)vbuf;
    }

    if (name != 0x1F03 /* GL_EXTENSIONS */) return s;

    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    static char *patched = NULL;
    pthread_mutex_lock(&mu);
    if (!patched) {
        const char *orig = (const char *)s;
        int need_unpack = (strstr(orig, "GL_EXT_unpack_subimage") == NULL);
        int need_map = (strstr(orig, "GL_EXT_map_buffer_range") == NULL);
        if (need_unpack || need_map) {
            size_t len = strlen(orig) + 64;
            patched = (char *)malloc(len);
            if (patched) {
                snprintf(patched, len, "%s%s%s", orig,
                         need_unpack ? " GL_EXT_unpack_subimage" : "",
                         need_map ? " GL_EXT_map_buffer_range" : "");
            }
        }
    }
    const unsigned char *ret = patched ? (const unsigned char *)patched : s;
    pthread_mutex_unlock(&mu);
    return ret;
}

/*
 * Sanitize GLSL ES 3.00+ shaders for Maleoon 910's strict compiler:
 *  1. Rewrite bare `GL_OES_standard_derivatives` in #if/#elif lines to
 *     `defined(GL_OES_standard_derivatives)` (Maleoon's preprocessor rejects
 *     undefined GL_* identifiers in #if with P0008, while KWin 6.7.x writes
 *     `#if GL_OES_standard_derivatives && ...` in #version 300 es shaders).
 *  2. Hoist any #extension directives that appear after non-preprocessor tokens
 *     (e.g. after `precision highp float;`, which Maleoon rejects per GLSL ES
 *     §3.3 with P0001) to immediately after `#version 3xx es`, mapping
 *     `GL_OES_EGL_image_external` -> `GL_OES_EGL_image_external_essl3` and
 *     dropping `GL_OES_standard_derivatives` (core in ESSL 3.00+).
 *  3. Inject `#define texture2D texture` when `texture2D` is used in ESSL 3.00+.
 */
static int line_is_non_preproc(const char *s, size_t len) {
    size_t i = 0;
    while (i < len && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r')) i++;
    if (i >= len) return 0;
    if (s[i] == '#') return 0;
    if (s[i] == '/' && i + 1 < len && (s[i + 1] == '/' || s[i + 1] == '*')) return 0;
    return 1;
}

static void m_glShaderSource(unsigned int shader, int count, const char *const *string, const int *length) {
    const struct hisi_egl_api *api = egl_api();
    if (!api->glShaderSource) return;
    if (count <= 0 || !string) { api->glShaderSource(shader, count, string, length); return; }

    size_t total = 0;
    for (int i = 0; i < count; i++) {
        if (!string[i]) continue;
        total += (length && length[i] >= 0) ? (size_t)length[i] : strlen(string[i]);
    }
    char *joined = (char *)malloc(total + 1);
    if (!joined) { api->glShaderSource(shader, count, string, length); return; }

    size_t pos = 0;
    for (int i = 0; i < count; i++) {
        if (!string[i]) continue;
        size_t n = (length && length[i] >= 0) ? (size_t)length[i] : strlen(string[i]);
        memcpy(joined + pos, string[i], n);
        pos += n;
    }
    joined[pos] = '\0';

    char *ver = strstr(joined, "#version 300 es");
    if (!ver) ver = strstr(joined, "#version 310 es");
    if (!ver) ver = strstr(joined, "#version 320 es");

    if (!ver) {
        free(joined);
        api->glShaderSource(shader, count, string, length);
        return;
    }

    int need_tex2d = (strstr(joined, "texture2D") != NULL && strstr(joined, "#define texture2D") == NULL);
    int has_std_deriv = (strstr(joined, "GL_OES_standard_derivatives") != NULL);
    int has_ext = (strstr(joined, "#extension") != NULL);

    if (!need_tex2d && !has_std_deriv && !has_ext) {
        free(joined);
        api->glShaderSource(shader, count, string, length);
        return;
    }

    char *ver_nl = strchr(ver, '\n');
    if (!ver_nl) {
        free(joined);
        api->glShaderSource(shader, count, string, length);
        return;
    }

    /* Build hoisted extension block and rewritten body after #version line */
    char hoisted[1024];
    size_t hoisted_len = 0;
    hoisted[0] = '\0';

    size_t body_cap = pos * 2 + 256;
    char *body = (char *)malloc(body_cap);
    if (!body) {
        free(joined);
        api->glShaderSource(shader, count, string, length);
        return;
    }
    size_t body_len = 0;
    int modified = 0;
    int saw_non_preproc = 0;
    int in_block_comment = 0;

    const char *p = ver_nl + 1;
    const char *end = joined + pos;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t line_len = nl ? (size_t)(nl - p + 1) : (size_t)(end - p);

        /* Trim leading whitespace to inspect preprocessor directives */
        size_t lead = 0;
        while (lead < line_len && (p[lead] == ' ' || p[lead] == '\t')) lead++;
        const char *t = p + lead;
        size_t tlen = line_len - lead;

        if (!in_block_comment && saw_non_preproc && tlen >= 10 && strncmp(t, "#extension", 10) == 0 &&
            (tlen == 10 || t[10] == ' ' || t[10] == '\t')) {
            /* Extract extension name token */
            size_t k = 10;
            while (k < tlen && (t[k] == ' ' || t[k] == '\t')) k++;
            size_t ns = k;
            while (k < tlen && ((t[k] >= 'A' && t[k] <= 'Z') || (t[k] >= 'a' && t[k] <= 'z') ||
                                (t[k] >= '0' && t[k] <= '9') || t[k] == '_')) {
                k++;
            }
            size_t nlen = k - ns;
            if (nlen > 0 && nlen < 96) {
                char ename[96];
                memcpy(ename, t + ns, nlen);
                ename[nlen] = '\0';
                const char *emit_name = ename;
                if (strcmp(ename, "GL_OES_standard_derivatives") == 0) {
                    emit_name = NULL; /* Core in ESSL 3.00+ */
                } else if (strcmp(ename, "GL_OES_EGL_image_external") == 0) {
                    emit_name = "GL_OES_EGL_image_external_essl3";
                }
                if (emit_name && strstr(hoisted, emit_name) == NULL) {
                    int w = snprintf(hoisted + hoisted_len, sizeof(hoisted) - hoisted_len,
                                     "#extension %s : enable\n", emit_name);
                    if (w > 0 && hoisted_len + (size_t)w < sizeof(hoisted)) {
                        hoisted_len += (size_t)w;
                    }
                }
            }
            /* Neutralize late #extension in place to preserve line structure */
            if (body_len + line_len + 4 >= body_cap) {
                body_cap = (body_len + line_len + 256) * 2;
                char *nb = (char *)realloc(body, body_cap);
                if (!nb) break;
                body = nb;
            }
            memcpy(body + body_len, "// ", 3);
            body_len += 3;
            memcpy(body + body_len, p, line_len);
            body_len += line_len;
            modified = 1;
            p += line_len;
            continue;
        }

        int is_if_expr = (tlen >= 4 && strncmp(t, "#if", 3) == 0 &&
                          (t[3] == ' ' || t[3] == '\t' || t[3] == '(')) ||
                         (tlen >= 6 && strncmp(t, "#elif", 5) == 0 &&
                          (t[5] == ' ' || t[5] == '\t' || t[5] == '('));
        if (!in_block_comment && has_std_deriv && is_if_expr) {
            /* Rewrite bare GL_OES_standard_derivatives -> defined(GL_OES_standard_derivatives) */
            const char *tok = "GL_OES_standard_derivatives";
            size_t tok_len = strlen(tok);
            const char *cur = p;
            const char *lend = p + line_len;
            while (cur < lend) {
                const char *hit = NULL;
                for (const char *s = cur; s + tok_len <= lend; s++) {
                    if (memcmp(s, tok, tok_len) == 0) { hit = s; break; }
                }
                if (!hit) {
                    size_t rem = (size_t)(lend - cur);
                    if (body_len + rem + 32 >= body_cap) {
                        body_cap = (body_len + rem + 256) * 2;
                        char *nb = (char *)realloc(body, body_cap);
                        if (!nb) break;
                        body = nb;
                    }
                    memcpy(body + body_len, cur, rem);
                    body_len += rem;
                    break;
                }
                int already_defined = (hit >= p + 8 && memcmp(hit - 8, "defined(", 8) == 0) ||
                                      (hit >= p + 8 && memcmp(hit - 8, "defined ", 8) == 0);
                size_t before = (size_t)(hit - cur);
                size_t add = before + tok_len + (already_defined ? 0 : 9);
                if (body_len + add + 32 >= body_cap) {
                    body_cap = (body_len + add + 256) * 2;
                    char *nb = (char *)realloc(body, body_cap);
                    if (!nb) break;
                    body = nb;
                }
                memcpy(body + body_len, cur, before);
                body_len += before;
                if (already_defined) {
                    memcpy(body + body_len, tok, tok_len);
                    body_len += tok_len;
                } else {
                    memcpy(body + body_len, "defined(", 8);
                    body_len += 8;
                    memcpy(body + body_len, tok, tok_len);
                    body_len += tok_len;
                    body[body_len++] = ')';
                    modified = 1;
                }
                cur = hit + tok_len;
            }
            p += line_len;
            continue;
        }

        if (!in_block_comment && !saw_non_preproc && line_is_non_preproc(p, line_len)) {
            saw_non_preproc = 1;
        }

        /* Track simple multi-line block comments */
        for (size_t i = 0; i + 1 < line_len; i++) {
            if (!in_block_comment && p[i] == '/' && p[i + 1] == '/') break;
            if (!in_block_comment && p[i] == '/' && p[i + 1] == '*') { in_block_comment = 1; i++; }
            else if (in_block_comment && p[i] == '*' && p[i + 1] == '/') { in_block_comment = 0; i++; }
        }

        if (body_len + line_len + 16 >= body_cap) {
            body_cap = (body_len + line_len + 256) * 2;
            char *nb = (char *)realloc(body, body_cap);
            if (!nb) break;
            body = nb;
        }
        memcpy(body + body_len, p, line_len);
        body_len += line_len;
        p += line_len;
    }

    if (modified || need_tex2d) {
        size_t prefix_len = (size_t)((ver_nl + 1) - joined);
        const char *tex_def = need_tex2d ? "#define texture2D texture\n" : "";
        size_t tex_def_len = strlen(tex_def);
        size_t out_len = prefix_len + hoisted_len + tex_def_len + body_len;
        char *out = (char *)malloc(out_len + 1);
        if (out) {
            size_t o = 0;
            memcpy(out + o, joined, prefix_len); o += prefix_len;
            if (hoisted_len) { memcpy(out + o, hoisted, hoisted_len); o += hoisted_len; }
            if (tex_def_len) { memcpy(out + o, tex_def, tex_def_len); o += tex_def_len; }
            memcpy(out + o, body, body_len); o += body_len;
            out[o] = '\0';
            const char *ptrs[1] = { out };
            int lens[1] = { (int)out_len };
            api->glShaderSource(shader, 1, ptrs, lens);
            free(out);
            free(body);
            free(joined);
            return;
        }
    }

    free(body);
    free(joined);
    api->glShaderSource(shader, count, string, length);
}

static unsigned int m_glGetGraphicsResetStatus(void) {
    const struct hisi_egl_api *api = egl_api();
    return api->glGetGraphicsResetStatus ? api->glGetGraphicsResetStatus() : 0;
}

/* ==================== Core & Extension EGL implementations ==================== */
static EGLenum m_findNativeDisplayPlatform(void *native_display) {
    if (!native_display || maleoon_is_xserver_process()) return EGL_NONE;
    if (is_wl_display_ptr(native_display)) return EGL_PLATFORM_WAYLAND_KHR;
    int foreign = 0;
    if (is_gbm_device_ptr(native_display) && unwrap_maleoon_gbm_device(native_display, &foreign) && !foreign) {
        return EGL_PLATFORM_GBM_KHR;
    }
    return EGL_NONE;
}

static EGLDisplay m_getPlatformDisplay(EGLenum platform, void *nativeDisplay, const EGLAttrib *attrib_list) {
    if (maleoon_is_xserver_process()) {
        if (maleoon_debug_enabled()) {
            fprintf(stderr, "[GLVND-MALEOON] Skipping X server process (%s); deferring to Mesa\n",
                    program_invocation_short_name ? program_invocation_short_name : "?");
        }
        return EGL_NO_DISPLAY;
    }
    if (!maleoon_has_hvgr_rw()) {
        return EGL_NO_DISPLAY;
    }
    if (platform == EGL_PLATFORM_X11_KHR || platform == EGL_PLATFORM_XCB_EXT ||
        platform == EGL_PLATFORM_SURFACELESS_MESA) {
        return EGL_NO_DISPLAY;
    }
    if (platform == EGL_PLATFORM_DEVICE_EXT) {
        if (nativeDisplay != &maleoon_device_obj) return EGL_NO_DISPLAY;
        platform = EGL_PLATFORM_GBM_KHR;
        nativeDisplay = NULL;
    }
    if (platform == EGL_NONE) {
        const char *qpa = getenv("QT_QPA_PLATFORM");
        if (qpa && strncmp(qpa, "xcb", 3) == 0) return EGL_NO_DISPLAY;
        if (!nativeDisplay && !getenv("WAYLAND_DISPLAY")) return EGL_NO_DISPLAY;
        if (nativeDisplay && !is_wl_display_ptr(nativeDisplay) && !is_gbm_device_ptr(nativeDisplay)) {
            return EGL_NO_DISPLAY;
        }
    }
    if (!maleoon_hisi_handle()) return EGL_NO_DISPLAY;
    const struct hisi_egl_api *api = egl_api();

    void *real_native = nativeDisplay;
    if (platform == EGL_PLATFORM_GBM_KHR || is_gbm_device_ptr(nativeDisplay)) {
        if (!nativeDisplay) {
            real_native = get_default_hisi_gbm_dev();
            if (!real_native) return EGL_NO_DISPLAY;
        } else {
            int foreign = 0;
            real_native = unwrap_maleoon_gbm_device(nativeDisplay, &foreign);
            if (foreign || !real_native) return EGL_NO_DISPLAY;
        }
        platform = EGL_PLATFORM_GBM_KHR;
    }

    EGLDisplay dpy = EGL_NO_DISPLAY;
    if (platform != EGL_NONE && api->eglGetPlatformDisplayEXT) {
        EGLint buf[64];
        EGLint *a = NULL;
        if (attrib_list) {
            size_t j = 0;
            for (size_t i = 0; attrib_list[i] != EGL_NONE && j + 2 < 64; i += 2) {
                if (attrib_list[i] == EGL_DEVICE_EXT) {
                    if ((void *)(uintptr_t)attrib_list[i + 1] != &maleoon_device_obj) return EGL_NO_DISPLAY;
                    continue;
                }
                buf[j++] = (EGLint)attrib_list[i];
                buf[j++] = (EGLint)attrib_list[i + 1];
            }
            buf[j] = EGL_NONE;
            a = buf;
        }
        dpy = api->eglGetPlatformDisplayEXT(platform, real_native, a);
    } else if (api->eglGetDisplay) {
        dpy = api->eglGetDisplay(real_native);
    }
    if (dpy) {
        record_dpy_platform(dpy, platform == EGL_NONE ? EGL_PLATFORM_WAYLAND_KHR : platform);
    }
    if (maleoon_debug_enabled()) {
        fprintf(stderr, "[GLVND-MALEOON] getPlatformDisplay(0x%x, %p) -> %p\n", platform, nativeDisplay, dpy);
    }
    return dpy;
}

static EGLBoolean m_eglTerminate(EGLDisplay dpy) {
    const struct hisi_egl_api *api = egl_api();
    EGLBoolean ok = api->eglTerminate ? api->eglTerminate(dpy) : EGL_FALSE;
    if (ok) forget_dpy_platform(dpy);
    return ok;
}

/*
 * Synchronize libGFX_hisi's async background wl_surface.attach + commit with
 * eglSwapBuffers* on Wayland displays. This prevents toolkits (Qt6/plasmashell
 * popups) from hiding/unmapping/recreating an xdg_surface before the frame
 * commit leaves libGFX_hisi's worker thread, eliminating xdg_surface error 3
 * at the root cause without requiring LD_PRELOAD on the host process.
 */
struct wl_commit_sync_api {
    uint64_t (*commit_seq_for)(void *);
    int (*wait_commit_for)(void *, uint64_t, int);
    int disabled;
};
static struct wl_commit_sync_api g_wl_sync;
static pthread_once_t g_wl_sync_once = PTHREAD_ONCE_INIT;

#define MAX_WL_SURF_MAP 128
static struct { EGLSurface egl_surf; void *wl_surf; } g_wl_surf_map[MAX_WL_SURF_MAP];
static pthread_mutex_t g_wl_surf_map_mu = PTHREAD_MUTEX_INITIALIZER;

static void *extract_wl_surface(void *native_win) {
    if (!native_win) return NULL;
    struct upstream_wl_egl_window *w = (struct upstream_wl_egl_window *)native_win;
    if (w->version == WL_EGL_WINDOW_VERSION && w->surface != NULL &&
        w->width > 0 && w->height > 0 && w->width < 32768 && w->height < 32768) {
        return w->surface;
    }
    return NULL;
}

static void record_wl_surf(EGLSurface egl_surf, void *wl_surf) {
    if (!egl_surf || !wl_surf) return;
    pthread_mutex_lock(&g_wl_surf_map_mu);
    int free_slot = -1;
    for (int i = 0; i < MAX_WL_SURF_MAP; i++) {
        if (g_wl_surf_map[i].egl_surf == egl_surf) {
            g_wl_surf_map[i].wl_surf = wl_surf;
            pthread_mutex_unlock(&g_wl_surf_map_mu);
            return;
        }
        if (!g_wl_surf_map[i].egl_surf && free_slot < 0) free_slot = i;
    }
    if (free_slot >= 0) {
        g_wl_surf_map[free_slot].egl_surf = egl_surf;
        g_wl_surf_map[free_slot].wl_surf = wl_surf;
    }
    pthread_mutex_unlock(&g_wl_surf_map_mu);
}

static void forget_wl_surf(EGLSurface egl_surf) {
    if (!egl_surf) return;
    pthread_mutex_lock(&g_wl_surf_map_mu);
    for (int i = 0; i < MAX_WL_SURF_MAP; i++) {
        if (g_wl_surf_map[i].egl_surf == egl_surf) {
            g_wl_surf_map[i].egl_surf = NULL;
            g_wl_surf_map[i].wl_surf = NULL;
            break;
        }
    }
    pthread_mutex_unlock(&g_wl_surf_map_mu);
}

static void *lookup_wl_surf(EGLSurface egl_surf) {
    if (!egl_surf) return NULL;
    void *ws = NULL;
    pthread_mutex_lock(&g_wl_surf_map_mu);
    for (int i = 0; i < MAX_WL_SURF_MAP; i++) {
        if (g_wl_surf_map[i].egl_surf == egl_surf) {
            ws = g_wl_surf_map[i].wl_surf;
            break;
        }
    }
    pthread_mutex_unlock(&g_wl_surf_map_mu);
    return ws;
}

static void init_wl_sync_once(void) {
    const char *env = getenv("MALEOON_ASYNC_SWAP");
    if (env && env[0] == '1') {
        g_wl_sync.disabled = 1;
        return;
    }
    void *wh = dlopen("libmaleoon_wl_cli.so.0", RTLD_LAZY | RTLD_NOLOAD);
    if (wh) {
        *(void **)(&g_wl_sync.commit_seq_for) = dlsym(wh, "maleoon_wl_commit_seq_for");
        *(void **)(&g_wl_sync.wait_commit_for) = dlsym(wh, "maleoon_wl_wait_commit_for");
    }
}

static inline uint64_t wl_swap_begin(EGLDisplay dpy, EGLSurface surf, void **wl_surf_out, int *want_wait) {
    *want_wait = 0;
    *wl_surf_out = NULL;
    if (lookup_dpy_platform(dpy) != EGL_PLATFORM_WAYLAND_KHR) return 0;
    pthread_once(&g_wl_sync_once, init_wl_sync_once);
    if (g_wl_sync.disabled || !g_wl_sync.commit_seq_for || !g_wl_sync.wait_commit_for) return 0;
    void *ws = lookup_wl_surf(surf);
    *wl_surf_out = ws;
    *want_wait = 1;
    return g_wl_sync.commit_seq_for(ws);
}

static inline void wl_swap_end(int want_wait, void *wl_surf, uint64_t prev_seq, EGLBoolean ok) {
    if (ok && want_wait && g_wl_sync.wait_commit_for) {
        g_wl_sync.wait_commit_for(wl_surf, prev_seq, 40);
    }
}

static EGLBoolean m_eglSwapBuffers(EGLDisplay dpy, EGLSurface surf) {
    const struct hisi_egl_api *api = egl_api();
    if (!api->eglSwapBuffers) return EGL_FALSE;
    int want_wait = 0;
    void *ws = NULL;
    uint64_t seq = wl_swap_begin(dpy, surf, &ws, &want_wait);
    EGLBoolean ok = api->eglSwapBuffers(dpy, surf);
    wl_swap_end(want_wait, ws, seq, ok);
    return ok;
}

static EGLBoolean m_eglSwapBuffersWithDamageKHR(EGLDisplay dpy, EGLSurface surf,
                                                const EGLint *rects, EGLint n_rects) {
    const struct hisi_egl_api *api = egl_api();
    int want_wait = 0;
    void *ws = NULL;
    uint64_t seq = wl_swap_begin(dpy, surf, &ws, &want_wait);
    EGLBoolean ok = api->eglSwapBuffersWithDamageKHR
                        ? api->eglSwapBuffersWithDamageKHR(dpy, surf, rects, n_rects)
                        : (api->eglSwapBuffers ? api->eglSwapBuffers(dpy, surf) : EGL_FALSE);
    wl_swap_end(want_wait, ws, seq, ok);
    return ok;
}

static EGLBoolean m_eglSwapBuffersWithDamageEXT(EGLDisplay dpy, EGLSurface surf,
                                                const EGLint *rects, EGLint n_rects) {
    const struct hisi_egl_api *api = egl_api();
    int want_wait = 0;
    void *ws = NULL;
    uint64_t seq = wl_swap_begin(dpy, surf, &ws, &want_wait);
    EGLBoolean ok = api->eglSwapBuffersWithDamageEXT
                        ? api->eglSwapBuffersWithDamageEXT(dpy, surf, rects, n_rects)
                        : (api->eglSwapBuffers ? api->eglSwapBuffers(dpy, surf) : EGL_FALSE);
    wl_swap_end(want_wait, ws, seq, ok);
    return ok;
}

static EGLBoolean m_eglDestroySurface(EGLDisplay dpy, EGLSurface surf) {
    forget_wl_surf(surf);
    const struct hisi_egl_api *api = egl_api();
    return api->eglDestroySurface ? api->eglDestroySurface(dpy, surf) : EGL_FALSE;
}

static EGLBoolean m_getSupportsAPI(EGLenum api) {
    return (api == EGL_OPENGL_ES_API) ? EGL_TRUE : EGL_FALSE;
}

static const char *m_getVendorString(int name) {
    if (name == __EGL_VENDOR_STRING_PLATFORM_EXTENSIONS) {
        return "EGL_KHR_platform_wayland EGL_EXT_platform_wayland "
               "EGL_KHR_platform_gbm EGL_MESA_platform_gbm "
               "EGL_EXT_device_query EGL_EXT_device_enumeration "
               "EGL_EXT_device_base EGL_EXT_explicit_device EGL_EXT_platform_device";
    }
    return NULL;
}

static EGLBoolean m_eglChooseConfig(EGLDisplay dpy, const EGLint *attribs, EGLConfig *configs,
                                    EGLint config_size, EGLint *num_config) {
    const struct hisi_egl_api *api = egl_api();
    if (!api->eglChooseConfig) return EGL_FALSE;
    EGLBoolean ok = api->eglChooseConfig(dpy, attribs, configs, config_size, num_config);
    if (ok && num_config && *num_config > 0) return ok;

    if (attribs) {
        EGLint patched[66];
        int j = 0;
        for (int i = 0; attribs[i] != EGL_NONE && i < 64 && j + 2 < 66; i += 2) {
            EGLint k = attribs[i], v = attribs[i + 1];
            if (k == 0x3040 /* EGL_RENDERABLE_TYPE */) {
                if (v & 0x0008) v = (v & ~0x0008) | 0x0004;
                if (v == 0) v = 0x0004;
            }
            if (k == 0x3033 /* EGL_SURFACE_TYPE */) {
                v = 0x0004;
            }
            patched[j++] = k;
            patched[j++] = v;
        }
        patched[j] = EGL_NONE;
        ok = api->eglChooseConfig(dpy, patched, configs, config_size, num_config);
        if (ok && num_config && *num_config > 0) return ok;
    }

    const EGLint minimal[] = { 0x3033, 0x0004, 0x3040, 0x0004, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, EGL_NONE };
    return api->eglChooseConfig(dpy, minimal, configs, config_size, num_config);
}

static EGLContext m_eglCreateContext(EGLDisplay dpy, EGLConfig config, EGLContext share_context,
                                     const EGLint *attrib_list) {
    const struct hisi_egl_api *api = egl_api();
    if (!api->eglCreateContext) return EGL_NO_CONTEXT;

    EGLenum cur_api = g_exports ? g_exports->getCurrentApi() : EGL_OPENGL_ES_API;
    if (cur_api != EGL_OPENGL_ES_API) {
        if (g_exports) g_exports->setEGLError(EGL_BAD_PARAMETER);
        return EGL_NO_CONTEXT;
    }

    if (attrib_list) {
        for (int i = 0; attrib_list[i] != EGL_NONE && i < 32; i += 2) {
            if (attrib_list[i] == EGL_CONTEXT_OPENGL_PROFILE_MASK) {
                if (g_exports) g_exports->setEGLError(EGL_BAD_ATTRIBUTE);
                return EGL_NO_CONTEXT;
            }
        }
    }

    if (api->eglBindAPI) api->eglBindAPI(EGL_OPENGL_ES_API);
    EGLContext ctx = api->eglCreateContext(dpy, config, share_context, attrib_list);
    if (ctx) return ctx;

    EGLint major = 2;
    if (attrib_list) {
        for (int i = 0; attrib_list[i] != EGL_NONE && i < 32; i += 2) {
            if (attrib_list[i] == EGL_CONTEXT_MAJOR_VERSION) major = attrib_list[i + 1];
        }
    }
    if (major > 3) major = 3;
    if (major < 2) major = 2;

    EGLConfig use_cfg = config;
    if (!use_cfg && api->eglChooseConfig) {
        const EGLint minimal[] = { 0x3033, 0x0004, 0x3040, 0x0004, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, EGL_NONE };
        EGLint n = 0;
        api->eglChooseConfig(dpy, minimal, &use_cfg, 1, &n);
    }

    EGLint clean[] = { EGL_CONTEXT_CLIENT_VERSION, major, EGL_NONE };
    ctx = api->eglCreateContext(dpy, use_cfg, share_context, clean);
    if (!ctx && major > 2) {
        clean[1] = 2;
        ctx = api->eglCreateContext(dpy, use_cfg, share_context, clean);
    }
    return ctx;
}

static EGLSurface m_eglCreateWindowSurface(EGLDisplay dpy, EGLConfig cfg, void *win, const EGLint *attribs) {
    const struct hisi_egl_api *api = egl_api();
    void *ws = (lookup_dpy_platform(dpy) == EGL_PLATFORM_WAYLAND_KHR) ? extract_wl_surface(win) : NULL;
    EGLSurface s = api->eglCreateWindowSurface ? api->eglCreateWindowSurface(dpy, cfg, adapt_native_window(dpy, win), attribs) : EGL_NO_SURFACE;
    if (s != EGL_NO_SURFACE && ws) record_wl_surf(s, ws);
    return s;
}

static EGLSurface m_eglCreatePlatformWindowSurface(EGLDisplay dpy, EGLConfig cfg, void *win,
                                                   const EGLAttrib *attribs) {
    EGLint buf[64];
    EGLint *a = convert_attribs(attribs, buf, 64);
    void *ws = (lookup_dpy_platform(dpy) == EGL_PLATFORM_WAYLAND_KHR) ? extract_wl_surface(win) : NULL;
    void *hw = adapt_native_window(dpy, win);
    const struct hisi_egl_api *api = egl_api();
    EGLSurface s = api->eglCreatePlatformWindowSurfaceEXT
                       ? api->eglCreatePlatformWindowSurfaceEXT(dpy, cfg, hw, a)
                       : (api->eglCreateWindowSurface ? api->eglCreateWindowSurface(dpy, cfg, hw, a) : EGL_NO_SURFACE);
    if (s != EGL_NO_SURFACE && ws) record_wl_surf(s, ws);
    return s;
}

static EGLSurface m_eglCreatePlatformWindowSurfaceEXT(EGLDisplay dpy, EGLConfig cfg, void *win,
                                                      const EGLint *attribs) {
    void *ws = (lookup_dpy_platform(dpy) == EGL_PLATFORM_WAYLAND_KHR) ? extract_wl_surface(win) : NULL;
    void *hw = adapt_native_window(dpy, win);
    const struct hisi_egl_api *api = egl_api();
    EGLSurface s = api->eglCreatePlatformWindowSurfaceEXT
                       ? api->eglCreatePlatformWindowSurfaceEXT(dpy, cfg, hw, attribs)
                       : (api->eglCreateWindowSurface ? api->eglCreateWindowSurface(dpy, cfg, hw, attribs) : EGL_NO_SURFACE);
    if (s != EGL_NO_SURFACE && ws) record_wl_surf(s, ws);
    return s;
}

static EGLSurface m_eglCreatePlatformPixmapSurface(EGLDisplay dpy, EGLConfig cfg, void *pix,
                                                   const EGLAttrib *attribs) {
    EGLint buf[64];
    EGLint *a = convert_attribs(attribs, buf, 64);
    const struct hisi_egl_api *api = egl_api();
    return api->eglCreatePixmapSurface ? api->eglCreatePixmapSurface(dpy, cfg, pix, a) : EGL_NO_SURFACE;
}

static EGLImageKHR m_eglCreateImageKHR(EGLDisplay dpy, EGLContext ctx, EGLenum target, void *buffer,
                                       const EGLint *attribs) {
    const struct hisi_egl_api *api = egl_api();
    void *real_buf = (target == EGL_NATIVE_PIXMAP_KHR) ? unwrap_maleoon_gbm_bo(buffer) : buffer;
    EGLImageKHR img = api->eglCreateImageKHR ? api->eglCreateImageKHR(dpy, ctx, target, real_buf, attribs) : EGL_NO_IMAGE;
    if (img != EGL_NO_IMAGE && target == EGL_LINUX_DMA_BUF_EXT_VAL) {
        dmabuf_track_image_create(img, dmabuf_attribs_is_xr24(attribs));
    }
    return img;
}

static EGLImage m_eglCreateImage(EGLDisplay dpy, EGLContext ctx, EGLenum target, void *buffer,
                                 const EGLAttrib *attribs) {
    EGLint buf[64];
    return m_eglCreateImageKHR(dpy, ctx, target, buffer, convert_attribs(attribs, buf, 64));
}

static EGLBoolean m_eglDestroyImage(EGLDisplay dpy, EGLImage img) {
    dmabuf_track_image_destroy(img);
    const struct hisi_egl_api *api = egl_api();
    return api->eglDestroyImageKHR ? api->eglDestroyImageKHR(dpy, img) : EGL_FALSE;
}

static EGLSync m_eglCreateSync(EGLDisplay dpy, EGLenum type, const EGLAttrib *attribs) {
    EGLint buf[64];
    return m_eglCreateSyncKHR(dpy, type, convert_attribs(attribs, buf, 64));
}

static EGLBoolean m_eglDestroySync(EGLDisplay dpy, EGLSync sync) {
    return m_eglDestroySyncKHR(dpy, sync);
}

static EGLint m_eglClientWaitSync(EGLDisplay dpy, EGLSync sync, EGLint flags, EGLTime timeout) {
    return m_eglClientWaitSyncKHR(dpy, sync, flags, timeout);
}

static EGLBoolean m_eglWaitSync(EGLDisplay dpy, EGLSync sync, EGLint flags) {
    return m_eglWaitSyncKHR(dpy, sync, flags) ? EGL_TRUE : EGL_FALSE;
}

static EGLBoolean m_eglGetSyncAttrib(EGLDisplay dpy, EGLSync sync, EGLint attribute, EGLAttrib *value) {
    EGLint v = 0;
    if (m_eglGetSyncAttribKHR(dpy, sync, attribute, &v)) {
        if (value) *value = (EGLAttrib)v;
        return EGL_TRUE;
    }
    return EGL_FALSE;
}

static EGLBoolean m_eglQueryDmaBufFormatsEXT(EGLDisplay dpy, EGLint max_formats,
                                             EGLint *formats, EGLint *num_formats) {
    if (!num_formats) return EGL_FALSE;
    const struct hisi_egl_api *api = egl_api();
    if (!api->eglQueryDmaBufFormatsEXT) return EGL_FALSE;

    EGLint total = 0;
    if (!api->eglQueryDmaBufFormatsEXT(dpy, 0, NULL, &total) || total < 0) return EGL_FALSE;
    if (max_formats <= 0 || !formats) {
        *num_formats = total;
        return EGL_TRUE;
    }

    EGLint cap = (max_formats < total) ? max_formats : total;
    /* libGFX_hisi quirk: if *num_formats is 0 on entry, it can leave it 0 */
    EGLint out_n = cap;
    if (!api->eglQueryDmaBufFormatsEXT(dpy, cap, formats, &out_n)) return EGL_FALSE;
    *num_formats = (out_n > 0 && out_n <= cap) ? out_n : cap;
    return EGL_TRUE;
}

static EGLBoolean m_eglQueryDmaBufModifiersEXT(EGLDisplay dpy, EGLint format, EGLint max_modifiers,
                                               EGLuint64KHR *modifiers, EGLBoolean *external_only,
                                               EGLint *num_modifiers) {
    if (!num_modifiers) return EGL_FALSE;
    const struct hisi_egl_api *api = egl_api();
    if (!api->eglQueryDmaBufModifiersEXT) return EGL_FALSE;

    EGLint raw_n = 0;
    if (!api->eglQueryDmaBufModifiersEXT(dpy, format, 0, NULL, NULL, &raw_n) || raw_n < 0) return EGL_FALSE;

    EGLuint64KHR list[32];
    EGLBoolean ext_list[32];
    EGLint count = 0;

    if (raw_n > 0) {
        EGLint fetch = (raw_n < 31) ? raw_n : 31;
        EGLint tmp_n = fetch;
        memset(list, 0, sizeof(list));
        memset(ext_list, 0, sizeof(ext_list));
        if (!api->eglQueryDmaBufModifiersEXT(dpy, format, fetch, list, ext_list, &tmp_n)) return EGL_FALSE;
        /* libGFX_hisi never writes *num_modifiers when modifiers != NULL */
        count = fetch;
    }

    /*
     * libGFX_hisi omits DRM_FORMAT_MOD_LINEAR (0x0) from RGB/RGBA formats
     * (reporting only Huawei HEBC 0x0900000000000002), even though its
     * eglCreateImageKHR(EGL_LINUX_DMA_BUF_EXT) imports linear buffers cleanly.
     * KWin <= 6.4 (e.g. Debian 13 Plasma 6.3.6) requires DRM_FORMAT_MOD_LINEAR
     * in EglDisplay::queryImportFormats() when KWIN_DRM_USE_MODIFIERS=0;
     * prepend linear (0x0) so linear scanout buffers negotiate properly.
     */
    int has_linear = 0;
    for (EGLint i = 0; i < count; i++) {
        if (list[i] == 0ULL) { has_linear = 1; break; }
    }
    if (count > 0 && !has_linear && count < 32) {
        memmove(&list[1], &list[0], (size_t)count * sizeof(list[0]));
        memmove(&ext_list[1], &ext_list[0], (size_t)count * sizeof(ext_list[0]));
        list[0] = 0ULL;
        ext_list[0] = EGL_FALSE;
        count++;
    }

    if (max_modifiers <= 0 || !modifiers) {
        *num_modifiers = count;
        return EGL_TRUE;
    }

    EGLint out_n = (max_modifiers < count) ? max_modifiers : count;
    for (EGLint i = 0; i < out_n; i++) {
        modifiers[i] = list[i];
        if (external_only) external_only[i] = ext_list[i];
    }
    *num_modifiers = out_n;
    return EGL_TRUE;
}

/* EGL_EXT_device_query / EGL_EXT_device_enumeration / EGL_EXT_device_drm */
static EGLBoolean m_eglQueryDisplayAttribEXT(EGLDisplay dpy, EGLint attribute, EGLAttrib *value) {
    if (!dpy || !value) return EGL_FALSE;
    if (attribute == EGL_DEVICE_EXT) {
        *value = (EGLAttrib)(uintptr_t)&maleoon_device_obj;
        if (g_exports && g_abi_minor >= 2 && g_exports->setVendorForDevice) {
            g_exports->setVendorForDevice(&maleoon_device_obj, g_vendor);
        }
        return EGL_TRUE;
    }
    return EGL_FALSE;
}

static EGLBoolean m_eglQueryDevicesEXT(EGLint max_devices, EGLDeviceEXT *devices, EGLint *num_devices) {
    if (!num_devices) return EGL_FALSE;
    if (maleoon_is_xserver_process() || !maleoon_has_hvgr_rw()) {
        *num_devices = 0;
        return EGL_TRUE;
    }
    if (devices && max_devices > 0) {
        devices[0] = &maleoon_device_obj;
        if (g_exports && g_abi_minor >= 2 && g_exports->setVendorForDevice) {
            g_exports->setVendorForDevice(&maleoon_device_obj, g_vendor);
        }
        *num_devices = 1;
    } else {
        *num_devices = 1;
    }
    return EGL_TRUE;
}

static const char *m_eglQueryDeviceStringEXT(EGLDeviceEXT device, EGLint name) {
    if (device != &maleoon_device_obj) return NULL;
    if (name == EGL_EXTENSIONS) return "EGL_EXT_device_drm EGL_EXT_device_drm_render_node";
    if (name == EGL_DRM_DEVICE_FILE_EXT) return maleoon_hisi_card_node();
    if (name == EGL_DRM_RENDER_NODE_FILE_EXT) return maleoon_hisi_render_node();
    return NULL;
}

static EGLBoolean m_eglQueryDeviceAttribEXT(EGLDeviceEXT device, EGLint attribute, EGLAttrib *value) {
    (void)device; (void)attribute; (void)value;
    return EGL_FALSE;
}

/* ==================== GLVND Dynamic EGL Extension Dispatch Stubs ==================== */
enum {
    DI_eglCreateImageKHR = 0,
    DI_eglDestroyImageKHR,
    DI_eglCreateSyncKHR,
    DI_eglDestroySyncKHR,
    DI_eglClientWaitSyncKHR,
    DI_eglWaitSyncKHR,
    DI_eglGetSyncAttribKHR,
    DI_eglDupNativeFenceFDANDROID,
    DI_eglCreatePlatformWindowSurfaceEXT,
    DI_eglQueryDmaBufFormatsEXT,
    DI_eglQueryDmaBufModifiersEXT,
    DI_eglSetDamageRegionKHR,
    DI_eglSwapBuffersWithDamageKHR,
    DI_eglSwapBuffersWithDamageEXT,
    DI_eglQueryDisplayAttribEXT,
    DI_eglQueryDeviceStringEXT,
    DI_eglQueryDeviceAttribEXT,
    DI_COUNT
};
static int g_disp_idx[DI_COUNT];

static void *fetch_dpy_fn(EGLDisplay dpy, int idx_enum) {
    g_exports->threadInit();
    __EGLvendorInfo *v = g_exports->getVendorFromDisplay(dpy);
    if (!v) { g_exports->setEGLError(EGL_BAD_DISPLAY); return NULL; }
    void *fn = (void *)g_exports->fetchDispatchEntry(v, g_disp_idx[idx_enum]);
    if (!fn) { g_exports->setEGLError(EGL_BAD_PARAMETER); return NULL; }
    g_exports->setLastVendor(v);
    return fn;
}

static EGLImageKHR disp_eglCreateImageKHR(EGLDisplay dpy, EGLContext ctx, EGLenum target, void *buf, const EGLint *attr) {
    EGLImageKHR (*fn)(EGLDisplay, EGLContext, EGLenum, void *, const EGLint *) = fetch_dpy_fn(dpy, DI_eglCreateImageKHR);
    return fn ? fn(dpy, ctx, target, buf, attr) : EGL_NO_IMAGE;
}
static EGLBoolean disp_eglDestroyImageKHR(EGLDisplay dpy, EGLImageKHR img) {
    EGLBoolean (*fn)(EGLDisplay, EGLImageKHR) = fetch_dpy_fn(dpy, DI_eglDestroyImageKHR);
    return fn ? fn(dpy, img) : EGL_FALSE;
}
static EGLSyncKHR disp_eglCreateSyncKHR(EGLDisplay dpy, EGLenum type, const EGLint *attr) {
    EGLSyncKHR (*fn)(EGLDisplay, EGLenum, const EGLint *) = fetch_dpy_fn(dpy, DI_eglCreateSyncKHR);
    return fn ? fn(dpy, type, attr) : EGL_NO_SYNC;
}
static EGLBoolean disp_eglDestroySyncKHR(EGLDisplay dpy, EGLSyncKHR sync) {
    EGLBoolean (*fn)(EGLDisplay, EGLSyncKHR) = fetch_dpy_fn(dpy, DI_eglDestroySyncKHR);
    return fn ? fn(dpy, sync) : EGL_FALSE;
}
static EGLint disp_eglClientWaitSyncKHR(EGLDisplay dpy, EGLSyncKHR sync, EGLint flags, EGLTimeKHR timeout) {
    EGLint (*fn)(EGLDisplay, EGLSyncKHR, EGLint, EGLTimeKHR) = fetch_dpy_fn(dpy, DI_eglClientWaitSyncKHR);
    return fn ? fn(dpy, sync, flags, timeout) : 0;
}
static EGLint disp_eglWaitSyncKHR(EGLDisplay dpy, EGLSyncKHR sync, EGLint flags) {
    EGLint (*fn)(EGLDisplay, EGLSyncKHR, EGLint) = fetch_dpy_fn(dpy, DI_eglWaitSyncKHR);
    return fn ? fn(dpy, sync, flags) : 0;
}
static EGLBoolean disp_eglGetSyncAttribKHR(EGLDisplay dpy, EGLSyncKHR sync, EGLint attr, EGLint *val) {
    EGLBoolean (*fn)(EGLDisplay, EGLSyncKHR, EGLint, EGLint *) = fetch_dpy_fn(dpy, DI_eglGetSyncAttribKHR);
    return fn ? fn(dpy, sync, attr, val) : EGL_FALSE;
}
static EGLint disp_eglDupNativeFenceFDANDROID(EGLDisplay dpy, EGLSyncKHR sync) {
    EGLint (*fn)(EGLDisplay, EGLSyncKHR) = fetch_dpy_fn(dpy, DI_eglDupNativeFenceFDANDROID);
    return fn ? fn(dpy, sync) : EGL_NO_NATIVE_FENCE_FD_ANDROID;
}
static EGLSurface disp_eglCreatePlatformWindowSurfaceEXT(EGLDisplay dpy, EGLConfig cfg, void *win, const EGLint *attr) {
    EGLSurface (*fn)(EGLDisplay, EGLConfig, void *, const EGLint *) = fetch_dpy_fn(dpy, DI_eglCreatePlatformWindowSurfaceEXT);
    return fn ? fn(dpy, cfg, win, attr) : EGL_NO_SURFACE;
}
static EGLBoolean disp_eglQueryDmaBufFormatsEXT(EGLDisplay dpy, EGLint max_f, EGLint *fmts, EGLint *num_f) {
    EGLBoolean (*fn)(EGLDisplay, EGLint, EGLint *, EGLint *) = fetch_dpy_fn(dpy, DI_eglQueryDmaBufFormatsEXT);
    return fn ? fn(dpy, max_f, fmts, num_f) : EGL_FALSE;
}
static EGLBoolean disp_eglQueryDmaBufModifiersEXT(EGLDisplay dpy, EGLint fmt, EGLint max_m, EGLuint64KHR *mods, EGLBoolean *ext, EGLint *num_m) {
    EGLBoolean (*fn)(EGLDisplay, EGLint, EGLint, EGLuint64KHR *, EGLBoolean *, EGLint *) = fetch_dpy_fn(dpy, DI_eglQueryDmaBufModifiersEXT);
    return fn ? fn(dpy, fmt, max_m, mods, ext, num_m) : EGL_FALSE;
}
static EGLBoolean disp_eglSetDamageRegionKHR(EGLDisplay dpy, EGLSurface surf, EGLint *rects, EGLint n_rects) {
    EGLBoolean (*fn)(EGLDisplay, EGLSurface, EGLint *, EGLint) = fetch_dpy_fn(dpy, DI_eglSetDamageRegionKHR);
    return fn ? fn(dpy, surf, rects, n_rects) : EGL_FALSE;
}
static EGLBoolean disp_eglSwapBuffersWithDamageKHR(EGLDisplay dpy, EGLSurface surf, const EGLint *rects, EGLint n_rects) {
    EGLBoolean (*fn)(EGLDisplay, EGLSurface, const EGLint *, EGLint) = fetch_dpy_fn(dpy, DI_eglSwapBuffersWithDamageKHR);
    return fn ? fn(dpy, surf, rects, n_rects) : EGL_FALSE;
}
static EGLBoolean disp_eglSwapBuffersWithDamageEXT(EGLDisplay dpy, EGLSurface surf, const EGLint *rects, EGLint n_rects) {
    EGLBoolean (*fn)(EGLDisplay, EGLSurface, const EGLint *, EGLint) = fetch_dpy_fn(dpy, DI_eglSwapBuffersWithDamageEXT);
    return fn ? fn(dpy, surf, rects, n_rects) : EGL_FALSE;
}
static EGLBoolean disp_eglQueryDisplayAttribEXT(EGLDisplay dpy, EGLint attr, EGLAttrib *val) {
    EGLBoolean (*fn)(EGLDisplay, EGLint, EGLAttrib *) = fetch_dpy_fn(dpy, DI_eglQueryDisplayAttribEXT);
    return fn ? fn(dpy, attr, val) : EGL_FALSE;
}
static const char *disp_eglQueryDeviceStringEXT(EGLDeviceEXT dev, EGLint name) {
    g_exports->threadInit();
    __EGLvendorInfo *v = g_exports->getVendorFromDevice(dev);
    if (!v) { g_exports->setEGLError(EGL_BAD_PARAMETER); return NULL; }
    const char *(*fn)(EGLDeviceEXT, EGLint) =
        (const char *(*)(EGLDeviceEXT, EGLint))g_exports->fetchDispatchEntry(v, g_disp_idx[DI_eglQueryDeviceStringEXT]);
    if (!fn) { g_exports->setEGLError(EGL_BAD_PARAMETER); return NULL; }
    g_exports->setLastVendor(v);
    return fn(dev, name);
}
static EGLBoolean disp_eglQueryDeviceAttribEXT(EGLDeviceEXT dev, EGLint attr, EGLAttrib *val) {
    g_exports->threadInit();
    __EGLvendorInfo *v = g_exports->getVendorFromDevice(dev);
    if (!v) { g_exports->setEGLError(EGL_BAD_PARAMETER); return EGL_FALSE; }
    EGLBoolean (*fn)(EGLDeviceEXT, EGLint, EGLAttrib *) =
        (EGLBoolean (*)(EGLDeviceEXT, EGLint, EGLAttrib *))g_exports->fetchDispatchEntry(v, g_disp_idx[DI_eglQueryDeviceAttribEXT]);
    if (!fn) { g_exports->setEGLError(EGL_BAD_PARAMETER); return EGL_FALSE; }
    g_exports->setLastVendor(v);
    return fn(dev, attr, val);
}

static const struct { const char *name; void *stub; int idx; } g_disp_table[] = {
    { "eglCreateImageKHR",                 (void *)disp_eglCreateImageKHR,                 DI_eglCreateImageKHR },
    { "eglDestroyImageKHR",                (void *)disp_eglDestroyImageKHR,                DI_eglDestroyImageKHR },
    { "eglCreateSyncKHR",                  (void *)disp_eglCreateSyncKHR,                  DI_eglCreateSyncKHR },
    { "eglDestroySyncKHR",                 (void *)disp_eglDestroySyncKHR,                 DI_eglDestroySyncKHR },
    { "eglClientWaitSyncKHR",              (void *)disp_eglClientWaitSyncKHR,              DI_eglClientWaitSyncKHR },
    { "eglWaitSyncKHR",                    (void *)disp_eglWaitSyncKHR,                    DI_eglWaitSyncKHR },
    { "eglGetSyncAttribKHR",               (void *)disp_eglGetSyncAttribKHR,               DI_eglGetSyncAttribKHR },
    { "eglDupNativeFenceFDANDROID",        (void *)disp_eglDupNativeFenceFDANDROID,        DI_eglDupNativeFenceFDANDROID },
    { "eglCreatePlatformWindowSurfaceEXT", (void *)disp_eglCreatePlatformWindowSurfaceEXT, DI_eglCreatePlatformWindowSurfaceEXT },
    { "eglQueryDmaBufFormatsEXT",          (void *)disp_eglQueryDmaBufFormatsEXT,          DI_eglQueryDmaBufFormatsEXT },
    { "eglQueryDmaBufModifiersEXT",        (void *)disp_eglQueryDmaBufModifiersEXT,        DI_eglQueryDmaBufModifiersEXT },
    { "eglSetDamageRegionKHR",             (void *)disp_eglSetDamageRegionKHR,             DI_eglSetDamageRegionKHR },
    { "eglSwapBuffersWithDamageKHR",       (void *)disp_eglSwapBuffersWithDamageKHR,       DI_eglSwapBuffersWithDamageKHR },
    { "eglSwapBuffersWithDamageEXT",       (void *)disp_eglSwapBuffersWithDamageEXT,       DI_eglSwapBuffersWithDamageEXT },
    { "eglQueryDisplayAttribEXT",          (void *)disp_eglQueryDisplayAttribEXT,          DI_eglQueryDisplayAttribEXT },
    { "eglQueryDeviceStringEXT",           (void *)disp_eglQueryDeviceStringEXT,           DI_eglQueryDeviceStringEXT },
    { "eglQueryDeviceAttribEXT",           (void *)disp_eglQueryDeviceAttribEXT,           DI_eglQueryDeviceAttribEXT },
};

static void *m_getDispatchAddress(const char *procName) {
    if (!procName) return NULL;
    for (size_t i = 0; i < sizeof(g_disp_table) / sizeof(g_disp_table[0]); i++) {
        if (strcmp(procName, g_disp_table[i].name) == 0) return g_disp_table[i].stub;
    }
    return NULL;
}

static void m_setDispatchIndex(const char *procName, int index) {
    if (!procName) return;
    for (size_t i = 0; i < sizeof(g_disp_table) / sizeof(g_disp_table[0]); i++) {
        if (strcmp(procName, g_disp_table[i].name) == 0) {
            g_disp_idx[g_disp_table[i].idx] = index;
            return;
        }
    }
}

static const struct { const char *name; void *fn; } g_proc_overrides[] = {
    /* GLES2 shims, DMA-BUF FBO sync & aarch64 reset-status aliases */
    { "glGetString",                       (void *)m_glGetString },
    { "glShaderSource",                    (void *)m_glShaderSource },
    { "glFlush",                           (void *)m_glFlush },
    { "glFinish",                          (void *)m_glFinish },
    { "glBindFramebuffer",                 (void *)m_glBindFramebuffer },
    { "glFramebufferTexture2D",            (void *)m_glFramebufferTexture2D },
    { "glFramebufferRenderbuffer",         (void *)m_glFramebufferRenderbuffer },
    { "glDeleteTextures",                  (void *)m_glDeleteTextures },
    { "glDeleteRenderbuffers",             (void *)m_glDeleteRenderbuffers },
    { "glDeleteFramebuffers",              (void *)m_glDeleteFramebuffers },
    { "glEGLImageTargetTexture2DOES",      (void *)m_glEGLImageTargetTexture2DOES },
    { "glEGLImageTargetRenderbufferStorageOES", (void *)m_glEGLImageTargetRenderbufferStorageOES },
    { "glGetGraphicsResetStatus",          (void *)m_glGetGraphicsResetStatus },
    { "glGetGraphicsResetStatusKHR",       (void *)m_glGetGraphicsResetStatus },
    { "glGetGraphicsResetStatusEXT",       (void *)m_glGetGraphicsResetStatus },
    { "glGetGraphicsResetStatusARB",       (void *)m_glGetGraphicsResetStatus },
    /* EGL shims, EGL 1.5 bridges & device extensions */
    { "eglInitialize",                     (void *)m_eglInitialize },
    { "eglTerminate",                      (void *)m_eglTerminate },
    { "eglQueryString",                    (void *)m_eglQueryString },
    { "eglMakeCurrent",                    (void *)m_eglMakeCurrent },
    { "eglSwapBuffers",                    (void *)m_eglSwapBuffers },
    { "eglSwapBuffersWithDamageKHR",       (void *)m_eglSwapBuffersWithDamageKHR },
    { "eglSwapBuffersWithDamageEXT",       (void *)m_eglSwapBuffersWithDamageEXT },
    { "eglChooseConfig",                   (void *)m_eglChooseConfig },
    { "eglCreateContext",                  (void *)m_eglCreateContext },
    { "eglCreateWindowSurface",            (void *)m_eglCreateWindowSurface },
    { "eglCreatePlatformWindowSurface",    (void *)m_eglCreatePlatformWindowSurface },
    { "eglCreatePlatformWindowSurfaceEXT", (void *)m_eglCreatePlatformWindowSurfaceEXT },
    { "eglCreatePlatformPixmapSurface",    (void *)m_eglCreatePlatformPixmapSurface },
    { "eglDestroySurface",                 (void *)m_eglDestroySurface },
    { "eglCreateImage",                    (void *)m_eglCreateImage },
    { "eglCreateImageKHR",                 (void *)m_eglCreateImageKHR },
    { "eglDestroyImage",                   (void *)m_eglDestroyImage },
    { "eglDestroyImageKHR",                (void *)m_eglDestroyImage },
    { "eglCreateSync",                     (void *)m_eglCreateSync },
    { "eglDestroySync",                    (void *)m_eglDestroySync },
    { "eglClientWaitSync",                 (void *)m_eglClientWaitSync },
    { "eglWaitSync",                       (void *)m_eglWaitSync },
    { "eglGetSyncAttrib",                  (void *)m_eglGetSyncAttrib },
    { "eglCreateSyncKHR",                  (void *)m_eglCreateSyncKHR },
    { "eglDestroySyncKHR",                 (void *)m_eglDestroySyncKHR },
    { "eglClientWaitSyncKHR",              (void *)m_eglClientWaitSyncKHR },
    { "eglWaitSyncKHR",                    (void *)m_eglWaitSyncKHR },
    { "eglGetSyncAttribKHR",               (void *)m_eglGetSyncAttribKHR },
    { "eglDupNativeFenceFDANDROID",        (void *)m_eglDupNativeFenceFDANDROID },
    { "eglQueryDmaBufFormatsEXT",          (void *)m_eglQueryDmaBufFormatsEXT },
    { "eglQueryDmaBufModifiersEXT",        (void *)m_eglQueryDmaBufModifiersEXT },
    { "eglQueryDisplayAttribEXT",          (void *)m_eglQueryDisplayAttribEXT },
    { "eglQueryDeviceStringEXT",           (void *)m_eglQueryDeviceStringEXT },
    { "eglQueryDeviceAttribEXT",           (void *)m_eglQueryDeviceAttribEXT },
    { "eglQueryDevicesEXT",                (void *)m_eglQueryDevicesEXT },
};

static void *m_getProcAddress(const char *procName) {
    if (!procName) return NULL;

    for (size_t i = 0; i < sizeof(g_proc_overrides) / sizeof(g_proc_overrides[0]); i++) {
        if (strcmp(procName, g_proc_overrides[i].name) == 0) return g_proc_overrides[i].fn;
    }

    void *h = maleoon_hisi_handle();
    if (!h) return NULL;
    const struct hisi_egl_api *api = egl_api();
    void *p = api->eglGetProcAddress ? (void *)api->eglGetProcAddress(procName) : NULL;
    if (!p) p = dlsym(h, procName);
    return p;
}

__attribute__((visibility("default")))
EGLBoolean __egl_Main(uint32_t version, const __EGLapiExports *exports,
                      __EGLvendorInfo *vendor, __EGLapiImports *imports) {
    if ((version >> 16) != 0) return EGL_FALSE;
    g_exports = exports;
    g_vendor = vendor;
    g_abi_minor = version & 0xFFFF;

    for (int i = 0; i < DI_COUNT; i++) g_disp_idx[i] = -1;

    imports->getPlatformDisplay = m_getPlatformDisplay;
    imports->getSupportsAPI = m_getSupportsAPI;
    imports->getVendorString = m_getVendorString;
    imports->getProcAddress = m_getProcAddress;
    imports->getDispatchAddress = m_getDispatchAddress;
    imports->setDispatchIndex = m_setDispatchIndex;
    imports->isPatchSupported = NULL;
    imports->initiatePatch = NULL;
    imports->releasePatch = NULL;
    imports->patchThreadAttach = NULL;
    imports->findNativeDisplayPlatform = m_findNativeDisplayPlatform;
    return EGL_TRUE;
}
