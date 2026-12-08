/* SPDX-License-Identifier: MIT */
/*
 * vita_gbm.c - Drop-in libgbm.so.1 for PlayStation Vita vita-drm KMS/SGX543MP4+
 *
 * Allocates zero-copy CDRAM scanout buffers via DRM_IOCTL_MODE_CREATE_DUMB so
 * SDL2 KMSDRM, Moonlight Embedded, mpv, and KMS OpenGL ES 2.0 apps render
 * directly into scanout framebuffers flipped by Sony IFTU Plane A.
 */

#include "vita_gl_internal.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define GBM_BO_IMPORT_WL_BUFFER		0x5501U
#define GBM_BO_IMPORT_EGL_IMAGE		0x5502U
#define GBM_BO_IMPORT_FD		0x5503U
#define GBM_BO_IMPORT_FD_MODIFIER	0x5504U

struct gbm_import_fd_data {
	int fd;
	uint32_t width;
	uint32_t height;
	uint32_t stride;
	uint32_t format;
};

struct gbm_import_fd_modifier_data {
	uint32_t width;
	uint32_t height;
	uint32_t format;
	uint32_t num_fds;
	int fds[4];
	int strides[4];
	int offsets[4];
	uint64_t modifier;
};

static int gbm_xioctl(int fd, unsigned long req, void *arg)
{
	int r;

	do {
		r = ioctl(fd, req, arg);
	} while (r == -1 && errno == EINTR);
	return r;
}

static uint32_t normalize_gbm_format(uint32_t format)
{
	if (format == GBM_BO_FORMAT_XRGB8888)
		return GBM_FORMAT_XRGB8888;
	if (format == GBM_BO_FORMAT_ARGB8888)
		return GBM_FORMAT_ARGB8888;
	return format;
}

static uint32_t gbm_format_bpp(uint32_t format)
{
	format = normalize_gbm_format(format);
	switch (format) {
	case GBM_FORMAT_XRGB8888:
	case GBM_FORMAT_ARGB8888:
	case GBM_FORMAT_XBGR8888:
	case GBM_FORMAT_ABGR8888:
		return 32U;
	case GBM_FORMAT_RGB565:
		return 16U;
	default:
		return 0U;
	}
}

VITA_GL_EXPORT int gbm_device_get_fd(struct gbm_device *gbm)
{
	return gbm ? gbm->fd : -1;
}

VITA_GL_EXPORT const char *gbm_device_get_backend_name(struct gbm_device *gbm)
{
	return gbm ? gbm->backend_name : "vita-drm";
}

VITA_GL_EXPORT int gbm_device_is_format_supported(struct gbm_device *gbm,
						  uint32_t format,
						  uint32_t usage)
{
	(void)gbm;
	(void)usage;
	return gbm_format_bpp(format) != 0U;
}

VITA_GL_EXPORT int gbm_device_get_format_modifier_plane_count(struct gbm_device *gbm,
							      uint32_t format,
							      uint64_t modifier)
{
	(void)gbm;
	if (modifier != 0ULL || gbm_format_bpp(format) == 0U)
		return -1;
	return 1;
}

VITA_GL_EXPORT void gbm_device_destroy(struct gbm_device *gbm)
{
	if (!gbm)
		return;
	gbm->magic = 0U;
	free(gbm);
}

VITA_GL_EXPORT struct gbm_device *gbm_create_device(int fd)
{
	struct gbm_device *gbm;

	if (fd < 0)
		return NULL;
	gbm = calloc(1, sizeof(*gbm));
	if (!gbm)
		return NULL;
	gbm->magic = VITA_GBM_DEV_MAGIC;
	gbm->fd = fd;
	memcpy(gbm->backend_name, "vita-drm", 9);
	return gbm;
}

VITA_GL_EXPORT struct gbm_bo *gbm_bo_create(struct gbm_device *gbm,
					    uint32_t width, uint32_t height,
					    uint32_t format, uint32_t flags)
{
	struct gbm_bo *bo;
	uint32_t bpp = gbm_format_bpp(format);

	if (!gbm || width == 0U || height == 0U || bpp == 0U)
		return NULL;

	bo = calloc(1, sizeof(*bo));
	if (!bo)
		return NULL;

	bo->magic = VITA_GBM_BO_MAGIC;
	bo->gbm = gbm;
	bo->width = width;
	bo->height = height;
	bo->format = normalize_gbm_format(format);
	bo->bpp = bpp;
	bo->flags = flags;

	if (flags & (GBM_BO_USE_SCANOUT | GBM_BO_USE_CURSOR)) {
		struct drm_mode_create_dumb creq;
		struct drm_mode_map_dumb mreq;

		memset(&creq, 0, sizeof(creq));
		creq.width = width;
		creq.height = height;
		creq.bpp = bpp;
		if (gbm_xioctl(gbm->fd, DRM_IOCTL_MODE_CREATE_DUMB, &creq) < 0) {
			free(bo);
			return NULL;
		}
		bo->handle.u32 = creq.handle;
		bo->stride = creq.pitch;
		bo->size = creq.size;
		bo->is_dumb = 1;

		memset(&mreq, 0, sizeof(mreq));
		mreq.handle = creq.handle;
		if (gbm_xioctl(gbm->fd, DRM_IOCTL_MODE_MAP_DUMB, &mreq) == 0) {
			void *m = mmap(NULL, (size_t)bo->size,
				       PROT_READ | PROT_WRITE, MAP_SHARED,
				       gbm->fd, (off_t)mreq.offset);
			if (m != MAP_FAILED)
				bo->map = m;
		}
	} else {
		struct drm_vita_gem_create gcreq;
		uint32_t stride = ((width * (bpp / 8U)) + 63U) & ~63U;

		memset(&gcreq, 0, sizeof(gcreq));
		gcreq.size = (uint64_t)stride * (uint64_t)height;
		gcreq.align = 4096U;
		if (gbm_xioctl(gbm->fd, DRM_IOCTL_VITA_GEM_CREATE, &gcreq) < 0) {
			free(bo);
			return NULL;
		}
		bo->handle.u32 = gcreq.handle;
		bo->stride = stride;
		bo->size = gcreq.size;
		bo->is_dumb = 0;

		void *m = mmap(NULL, (size_t)bo->size, PROT_READ | PROT_WRITE,
			       MAP_SHARED, gbm->fd, (off_t)gcreq.mmap_offset);
		if (m != MAP_FAILED)
			bo->map = m;
	}

	return bo;
}

VITA_GL_EXPORT struct gbm_bo *gbm_bo_create_with_modifiers(struct gbm_device *gbm,
							   uint32_t width,
							   uint32_t height,
							   uint32_t format,
							   const uint64_t *modifiers,
							   const unsigned int count)
{
	unsigned int i;
	int ok = (count == 0U || !modifiers);

	for (i = 0; i < count; i++) {
		if (modifiers[i] == 0ULL)
			ok = 1;
	}
	if (!ok)
		return NULL;
	return gbm_bo_create(gbm, width, height, format,
			     GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING | GBM_BO_USE_LINEAR);
}

VITA_GL_EXPORT struct gbm_bo *gbm_bo_create_with_modifiers2(struct gbm_device *gbm,
							    uint32_t width,
							    uint32_t height,
							    uint32_t format,
							    const uint64_t *modifiers,
							    const unsigned int count,
							    uint32_t flags)
{
	(void)modifiers;
	(void)count;
	return gbm_bo_create(gbm, width, height, format, flags);
}

VITA_GL_EXPORT struct gbm_bo *gbm_bo_import(struct gbm_device *gbm,
					    uint32_t type, void *buffer,
					    uint32_t flags)
{
	struct drm_prime_handle ph;
	struct drm_vita_gem_info ginfo;
	struct gbm_bo *bo;
	uint32_t w = 0, h = 0, stride = 0, fmt = 0;
	int prime_fd = -1;

	if (!gbm || !buffer)
		return NULL;

	if (type == GBM_BO_IMPORT_FD) {
		struct gbm_import_fd_data *d = buffer;

		prime_fd = d->fd;
		w = d->width;
		h = d->height;
		stride = d->stride;
		fmt = d->format;
	} else if (type == GBM_BO_IMPORT_FD_MODIFIER) {
		struct gbm_import_fd_modifier_data *d = buffer;

		if (d->num_fds < 1U)
			return NULL;
		prime_fd = d->fds[0];
		w = d->width;
		h = d->height;
		stride = (uint32_t)d->strides[0];
		fmt = d->format;
	} else {
		return NULL;
	}

	memset(&ph, 0, sizeof(ph));
	ph.fd = prime_fd;
	if (gbm_xioctl(gbm->fd, DRM_IOCTL_PRIME_FD_TO_HANDLE, &ph) < 0)
		return NULL;

	bo = calloc(1, sizeof(*bo));
	if (!bo)
		return NULL;
	bo->magic = VITA_GBM_BO_MAGIC;
	bo->gbm = gbm;
	bo->width = w;
	bo->height = h;
	bo->stride = stride;
	bo->format = normalize_gbm_format(fmt);
	bo->bpp = gbm_format_bpp(fmt);
	bo->flags = flags;
	bo->handle.u32 = ph.handle;

	memset(&ginfo, 0, sizeof(ginfo));
	ginfo.handle = ph.handle;
	if (gbm_xioctl(gbm->fd, DRM_IOCTL_VITA_GEM_INFO, &ginfo) == 0)
		bo->size = ginfo.size;
	else
		bo->size = (uint64_t)stride * (uint64_t)h;
	return bo;
}

VITA_GL_EXPORT void *gbm_bo_map(struct gbm_bo *bo, uint32_t x, uint32_t y,
				uint32_t width, uint32_t height, uint32_t flags,
				uint32_t *stride, void **map_data)
{
	(void)width;
	(void)height;
	(void)flags;
	if (!bo || !bo->map)
		return NULL;
	if (stride)
		*stride = bo->stride;
	if (map_data)
		*map_data = bo;
	return (uint8_t *)bo->map + (size_t)y * bo->stride +
	       (size_t)x * (bo->bpp / 8U);
}

VITA_GL_EXPORT void gbm_bo_unmap(struct gbm_bo *bo, void *map_data)
{
	(void)bo;
	(void)map_data;
}

VITA_GL_EXPORT uint32_t gbm_bo_get_width(struct gbm_bo *bo)
{
	return bo ? bo->width : 0U;
}

VITA_GL_EXPORT uint32_t gbm_bo_get_height(struct gbm_bo *bo)
{
	return bo ? bo->height : 0U;
}

VITA_GL_EXPORT uint32_t gbm_bo_get_stride(struct gbm_bo *bo)
{
	return bo ? bo->stride : 0U;
}

VITA_GL_EXPORT uint32_t gbm_bo_get_stride_for_plane(struct gbm_bo *bo, int plane)
{
	return (bo && plane == 0) ? bo->stride : 0U;
}

VITA_GL_EXPORT uint32_t gbm_bo_get_format(struct gbm_bo *bo)
{
	return bo ? bo->format : 0U;
}

VITA_GL_EXPORT uint32_t gbm_bo_get_bpp(struct gbm_bo *bo)
{
	return bo ? bo->bpp : 0U;
}

VITA_GL_EXPORT uint32_t gbm_bo_get_offset(struct gbm_bo *bo, int plane)
{
	(void)bo;
	(void)plane;
	return 0U;
}

VITA_GL_EXPORT struct gbm_device *gbm_bo_get_device(struct gbm_bo *bo)
{
	return bo ? bo->gbm : NULL;
}

VITA_GL_EXPORT union gbm_bo_handle gbm_bo_get_handle(struct gbm_bo *bo)
{
	union gbm_bo_handle h = { .u64 = 0 };

	return bo ? bo->handle : h;
}

VITA_GL_EXPORT int gbm_bo_get_fd(struct gbm_bo *bo)
{
	struct drm_prime_handle ph;

	if (!bo || !bo->gbm)
		return -1;
	memset(&ph, 0, sizeof(ph));
	ph.handle = bo->handle.u32;
	ph.flags = O_CLOEXEC | O_RDWR;
	if (gbm_xioctl(bo->gbm->fd, DRM_IOCTL_PRIME_HANDLE_TO_FD, &ph) < 0)
		return -1;
	return ph.fd;
}

VITA_GL_EXPORT int gbm_bo_get_plane_count(struct gbm_bo *bo)
{
	return bo ? 1 : 0;
}

VITA_GL_EXPORT union gbm_bo_handle gbm_bo_get_handle_for_plane(struct gbm_bo *bo,
							       int plane)
{
	union gbm_bo_handle h = { .u64 = 0 };

	return (bo && plane == 0) ? bo->handle : h;
}

VITA_GL_EXPORT int gbm_bo_get_fd_for_plane(struct gbm_bo *bo, int plane)
{
	return (plane == 0) ? gbm_bo_get_fd(bo) : -1;
}

VITA_GL_EXPORT uint64_t gbm_bo_get_modifier(struct gbm_bo *bo)
{
	(void)bo;
	return 0ULL;
}

VITA_GL_EXPORT int gbm_bo_write(struct gbm_bo *bo, const void *buf, size_t count)
{
	if (!bo || !bo->map || !buf || count > bo->size)
		return -1;
	memcpy(bo->map, buf, count);
	return 0;
}

VITA_GL_EXPORT void gbm_bo_set_user_data(struct gbm_bo *bo, void *data,
					 void (*destroy_user_data)(struct gbm_bo *, void *))
{
	if (!bo)
		return;
	bo->user_data = data;
	bo->destroy_user_data = destroy_user_data;
}

VITA_GL_EXPORT void *gbm_bo_get_user_data(struct gbm_bo *bo)
{
	return bo ? bo->user_data : NULL;
}

VITA_GL_EXPORT void gbm_bo_destroy(struct gbm_bo *bo)
{
	if (!bo || bo->is_surface_owned)
		return;
	if (bo->destroy_user_data)
		bo->destroy_user_data(bo, bo->user_data);
	if (bo->map)
		munmap(bo->map, (size_t)bo->size);
	if (bo->gbm && bo->handle.u32) {
		if (bo->is_dumb) {
			struct drm_mode_destroy_dumb dreq = { bo->handle.u32 };

			gbm_xioctl(bo->gbm->fd, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
		} else {
			struct drm_gem_close cl = { bo->handle.u32, 0 };

			gbm_xioctl(bo->gbm->fd, DRM_IOCTL_GEM_CLOSE, &cl);
		}
	}
	bo->magic = 0U;
	free(bo);
}

VITA_GL_EXPORT struct gbm_surface *gbm_surface_create(struct gbm_device *gbm,
						      uint32_t width,
						      uint32_t height,
						      uint32_t format,
						      uint32_t flags)
{
	struct gbm_surface *surf;
	int i;

	if (!gbm || width == 0U || height == 0U)
		return NULL;

	surf = calloc(1, sizeof(*surf));
	if (!surf)
		return NULL;

	surf->magic = VITA_GBM_SURF_MAGIC;
	surf->gbm = gbm;
	surf->width = width;
	surf->height = height;
	surf->format = normalize_gbm_format(format);
	surf->flags = flags | GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING;

	for (i = 0; i < VITA_GBM_SURF_BUFFERS; i++) {
		surf->bos[i] = gbm_bo_create(gbm, width, height, surf->format,
					     surf->flags);
		if (!surf->bos[i]) {
			int j;

			for (j = 0; j < i; j++) {
				surf->bos[j]->is_surface_owned = 0;
				gbm_bo_destroy(surf->bos[j]);
			}
			free(surf);
			return NULL;
		}
		surf->bos[i]->is_surface_owned = 1;
	}
	surf->back_idx = 0;
	surf->front_idx = 0;
	surf->has_front = 0;
	return surf;
}

VITA_GL_EXPORT struct gbm_surface *
gbm_surface_create_with_modifiers(struct gbm_device *gbm,
				  uint32_t width, uint32_t height,
				  uint32_t format,
				  const uint64_t *modifiers,
				  const unsigned int count)
{
	(void)modifiers;
	(void)count;
	return gbm_surface_create(gbm, width, height, format,
				  GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);
}

VITA_GL_EXPORT struct gbm_surface *
gbm_surface_create_with_modifiers2(struct gbm_device *gbm,
				   uint32_t width, uint32_t height,
				   uint32_t format,
				   const uint64_t *modifiers,
				   const unsigned int count,
				   uint32_t flags)
{
	(void)modifiers;
	(void)count;
	return gbm_surface_create(gbm, width, height, format, flags);
}

VITA_GL_EXPORT struct gbm_bo *gbm_surface_lock_front_buffer(struct gbm_surface *surf)
{
	struct gbm_bo *bo;

	if (!surf)
		return NULL;
	bo = surf->bos[surf->front_idx];
	if (bo)
		bo->locked = 1;
	surf->has_front = 0;
	return bo;
}

VITA_GL_EXPORT void gbm_surface_release_buffer(struct gbm_surface *surf,
					       struct gbm_bo *bo)
{
	if (!surf || !bo)
		return;
	bo->locked = 0;
}

VITA_GL_EXPORT int gbm_surface_has_free_buffers(struct gbm_surface *surf)
{
	int i;

	if (!surf)
		return 0;
	for (i = 0; i < VITA_GBM_SURF_BUFFERS; i++) {
		if (surf->bos[i] && !surf->bos[i]->locked)
			return 1;
	}
	return 0;
}

VITA_GL_EXPORT void gbm_surface_destroy(struct gbm_surface *surf)
{
	int i;

	if (!surf)
		return;
	for (i = 0; i < VITA_GBM_SURF_BUFFERS; i++) {
		if (surf->bos[i]) {
			surf->bos[i]->is_surface_owned = 0;
			gbm_bo_destroy(surf->bos[i]);
		}
	}
	surf->magic = 0U;
	free(surf);
}
