/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef LIBRETRO_DISK_PATCH_H
#define LIBRETRO_DISK_PATCH_H

#include <stdbool.h>
#include <stddef.h>

bool disk_patch_save_path(const char *save_directory, const char *base_path,
			  char *path, size_t path_size);
bool disk_patch_apply(const char *base_path, const char *save_directory,
		      char *mounted_path, size_t mounted_path_size);
bool disk_patch_write(const char *base_path, const char *save_directory,
		      const char *current_path);

#endif
