/* SPDX-License-Identifier: GPL-3.0-only */
/* Owns libretro disk-control callbacks and disk image state. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "disk_patch.h"
#include "libretro_internal.h"
#include "src/vdisk.h"
#include "src/vdrive.h"
#include "src/xroar.h"

#define DISK_IMAGE_MAX 64
#define RSDOS_DIRECTORY_TRACK 17
#define RSDOS_DIRECTORY_FIRST_SECTOR 3
#define RSDOS_DIRECTORY_SECTOR_COUNT 9
#define RSDOS_DIRECTORY_ENTRY_SIZE 32
#define RSDOS_DIRECTORY_ENTRIES_PER_SECTOR 8

struct libretro_disk_image {
	char *path;
	char *label;
};

static retro_environment_t environ_cb;
static struct libretro_disk_image disk_images[DISK_IMAGE_MAX];
static unsigned disk_image_count;
static unsigned disk_image_index;
static bool disk_ejected;
static char disk_base_path[4096];
static char disk_mounted_path[4096];
static bool disk_patch_mount_safe;

static void free_image_label(struct libretro_disk_image *image) {
	free(image->path);
	free(image->label);
	memset(image, 0, sizeof(*image));
}

static char *image_label_from_path(const char *path) {
	const char *name = strrchr(path, '/');
	name = name ? name + 1 : path;
	size_t length = strlen(name);
	const char *dot = strrchr(name, '.');
	if (dot && dot != name)
		length = (size_t)(dot - name);
	char *label = malloc(length + 1);
	if (!label)
		return NULL;
	memcpy(label, name, length);
	label[length] = '\0';
	return label;
}

static bool set_image_path(unsigned index, const char *path) {
	if (index >= DISK_IMAGE_MAX)
		return false;
	free_image_label(&disk_images[index]);
	if (path) {
		disk_images[index].path = strdup(path);
		disk_images[index].label = image_label_from_path(path);
		if (!disk_images[index].path)
			return false;
	}
	return true;
}

static void clear_disk_images(void) {
	for (unsigned i = 0; i < disk_image_count; ++i)
		free_image_label(&disk_images[i]);
	disk_image_count = 0;
	disk_image_index = 0;
	disk_ejected = false;
}

static unsigned find_disk_image(const char *path) {
	if (!path)
		return disk_image_count;
	for (unsigned i = 0; i < disk_image_count; ++i)
		if (disk_images[i].path && strcmp(disk_images[i].path, path) == 0)
			return i;
	return disk_image_count;
}

static bool disk_extension(const char *path) {
	int filetype = xroar_filetype_by_ext(path);
	return filetype == FILETYPE_VDK ||
	       filetype == FILETYPE_JVC ||
	       filetype == FILETYPE_OS9 ||
	       filetype == FILETYPE_DMK;
}

static bool playlist_extension(const char *path) {
	const char *dot = strrchr(path, '.');
	if (!dot)
		return false;
	char extension[6];
	size_t length = strlen(dot + 1);
	if (length >= sizeof(extension))
		return false;
	for (size_t i = 0; i < length; ++i)
		extension[i] = (char)tolower((unsigned char)dot[1 + i]);
	extension[length] = '\0';
	return strcmp(extension, "m3u") == 0 ||
	       strcmp(extension, "m3u8") == 0;
}

static char *trim_line(char *line) {
	while (*line && isspace((unsigned char)*line))
		line++;
	char *end = line + strlen(line);
	while (end > line && isspace((unsigned char)end[-1]))
		*--end = '\0';
	return line;
}

static char *playlist_path(const char *playlist, const char *entry) {
	if (entry[0] == '/')
		return strdup(entry);

	const char *slash = strrchr(playlist, '/');
	if (!slash)
		return strdup(entry);

	size_t directory_length = (size_t)(slash - playlist);
	size_t entry_length = strlen(entry);
	char *path = malloc(directory_length + 1 + entry_length + 1);
	if (!path)
		return NULL;
	memcpy(path, playlist, directory_length);
	path[directory_length] = '/';
	memcpy(path + directory_length + 1, entry, entry_length + 1);
	return path;
}

static bool disk_set_eject_state(bool ejected);
static bool disk_set_image_index(unsigned index);

static bool save_disk_patch(struct vdisk *disk) {
	if (!disk || !libretro_options_disk_write_back())
		return true;
	if (!disk_patch_mount_safe)
		return true;
	const char *save_directory = libretro_options_save_directory();
	if (!save_directory || !*save_directory || !disk_base_path[0])
		return false;

	char temporary_template[] = "/tmp/librexroar-disk-save-XXXXXX";
	int fd = mkstemp(temporary_template);
	if (fd < 0)
		return false;
	close(fd);

	char *old_filename = disk->filename;
	bool old_write_back = disk->write_back;
	bool old_write_protect = disk->write_protect;
	bool old_new_disk = disk->new_disk;
	bool old_dirty = disk->dirty;

	disk->filename = strdup(temporary_template);
	disk->write_back = true;
	disk->write_protect = false;
	disk->new_disk = true;
	disk->dirty = true;
	int result = vdisk_save(disk);
	char *saved_filename = disk->filename;

	disk->filename = old_filename;
	disk->write_back = old_write_back;
	disk->write_protect = old_write_protect;
	disk->new_disk = old_new_disk;
	disk->dirty = old_dirty;

	bool success = result == 0 &&
		       disk_patch_write(disk_base_path, save_directory,
					temporary_template);
	free(saved_filename);
	unlink(temporary_template);
	return success;
}

static bool disk_set_eject_state(bool ejected) {
	disk_ejected = ejected;
	if (!xroar.vdrive_interface)
		return true;
	if (ejected) {
		struct vdisk *disk =
			vdrive_disk_in_drive(xroar.vdrive_interface, 0);
		if (disk) {
			(void)save_disk_patch(disk);
			disk->write_back = false;
		}
		vdrive_eject_disk(xroar.vdrive_interface, 0);
		disk_image_index = disk_image_count;
		return true;
	}
	if (disk_image_index >= disk_image_count)
		return true;
	const char *path = disk_images[disk_image_index].path;
	if (!path)
		return false;
	strncpy(disk_base_path, path, sizeof(disk_base_path) - 1);
	disk_base_path[sizeof(disk_base_path) - 1] = '\0';
	const char *save_directory = libretro_options_save_directory();
	disk_patch_mount_safe =
		save_directory && *save_directory &&
		disk_patch_apply(disk_base_path, save_directory,
				 disk_mounted_path, sizeof(disk_mounted_path));
	if (!disk_patch_mount_safe) {
		fprintf(stderr,
			"[xroar-libretro] Unable to apply disk patch; mounting original content without writeback.\n");
		strncpy(disk_mounted_path, path, sizeof(disk_mounted_path) - 1);
		disk_mounted_path[sizeof(disk_mounted_path) - 1] = '\0';
	}
	disk_mounted_path[sizeof(disk_mounted_path) - 1] = '\0';
	struct vdisk *disk = vdisk_load(disk_mounted_path);
	if (!disk)
		return false;
	disk->write_back = disk_patch_mount_safe &&
			   libretro_options_disk_write_back();
	disk->write_protect = libretro_options_disk_write_protect();
	vdrive_insert_disk(xroar.vdrive_interface, 0, disk);
	vdisk_unref(disk);
	if (strcmp(disk_mounted_path, disk_base_path) != 0)
		unlink(disk_mounted_path);
	disk_ejected = false;
	return true;
}

static bool disk_get_eject_state(void) {
	return disk_ejected;
}

static unsigned disk_get_image_index(void) {
	if (disk_ejected)
		return disk_image_count;
	return disk_image_index;
}

static bool disk_set_image_index(unsigned index) {
	if (!disk_ejected)
		return false;
	if (index >= disk_image_count)
		index = disk_image_count;
	disk_image_index = index;
	return true;
}

static unsigned disk_get_num_images(void) {
	return disk_image_count;
}

static bool disk_replace_image_index(unsigned index,
				     const struct retro_game_info *info) {
	if (!disk_ejected)
		return false;
	if (index >= disk_image_count)
		return false;
	if (!info) {
		free_image_label(&disk_images[index]);
		for (unsigned i = index; i + 1 < disk_image_count; ++i)
			disk_images[i] = disk_images[i + 1];
		memset(&disk_images[disk_image_count - 1], 0,
		       sizeof(disk_images[0]));
		disk_image_count--;
		if (disk_image_index >= disk_image_count)
			disk_image_index = disk_image_count;
		return true;
	}
	if (!set_image_path(index, info->path))
		return false;
	if (disk_image_index == index)
		disk_ejected = true;
	return true;
}

static bool disk_add_image_index(void) {
	if (disk_image_count >= DISK_IMAGE_MAX)
		return false;
	memset(&disk_images[disk_image_count], 0, sizeof(disk_images[0]));
	disk_image_count++;
	return true;
}

static bool disk_set_initial_image(unsigned index, const char *path) {
	if (index >= disk_image_count || !path ||
	    !disk_images[index].path ||
	    strcmp(disk_images[index].path, path) != 0)
		return false;
	disk_image_index = index;
	disk_ejected = false;
	return true;
}

static bool disk_get_image_path(unsigned index, char *path, size_t length) {
	if (index >= disk_image_count || !disk_images[index].path ||
	    !path || length == 0)
		return false;
	if (snprintf(path, length, "%s", disk_images[index].path) >= (int)length)
		return false;
	return true;
}

static bool disk_get_image_label(unsigned index, char *label, size_t length) {
	if (index >= disk_image_count || !disk_images[index].label ||
	    !label || length == 0)
		return false;
	if (snprintf(label, length, "%s", disk_images[index].label) >= (int)length)
		return false;
	return true;
}

static struct retro_disk_control_ext_callback disk_control_callback = {
	.set_eject_state = disk_set_eject_state,
	.get_eject_state = disk_get_eject_state,
	.get_image_index = disk_get_image_index,
	.set_image_index = disk_set_image_index,
	.get_num_images = disk_get_num_images,
	.replace_image_index = disk_replace_image_index,
	.add_image_index = disk_add_image_index,
	.set_initial_image = disk_set_initial_image,
	.get_image_path = disk_get_image_path,
	.get_image_label = disk_get_image_label,
};

void libretro_disk_set_environment(retro_environment_t cb) {
	environ_cb = cb;
}

void libretro_disk_init(void) {
	if (!environ_cb)
		return;
	if (!environ_cb(RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE,
			&disk_control_callback)) {
		struct retro_disk_control_callback legacy = {
			.set_eject_state = disk_control_callback.set_eject_state,
			.get_eject_state = disk_control_callback.get_eject_state,
			.get_image_index = disk_control_callback.get_image_index,
			.set_image_index = disk_control_callback.set_image_index,
			.get_num_images = disk_control_callback.get_num_images,
			.replace_image_index = disk_control_callback.replace_image_index,
			.add_image_index = disk_control_callback.add_image_index,
		};
		(void)environ_cb(RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE,
				 &legacy);
	}
}

void libretro_disk_reset(void) {
	disk_ejected = false;
	disk_image_index = 0;
	disk_mounted_path[0] = '\0';
	disk_patch_mount_safe = false;
}

bool libretro_disk_prepare_playlist(const char *path,
				    char *disk_path, size_t disk_path_size) {
	if (!path || !disk_path || disk_path_size == 0 ||
	    !playlist_extension(path))
		return false;

	clear_disk_images();
	FILE *playlist = fopen(path, "r");
	if (!playlist)
		return false;
	char *line = NULL;
	size_t line_capacity = 0;
	while (disk_image_count < DISK_IMAGE_MAX &&
	       getline(&line, &line_capacity, playlist) >= 0) {
		char *entry = trim_line(line);
		if (!entry[0] || entry[0] == '#')
			continue;
		char *resolved = playlist_path(path, entry);
		if (!resolved)
			continue;
		if (!disk_extension(resolved)) {
			free(resolved);
			continue;
		}
		set_image_path(disk_image_count, resolved);
		free(resolved);
		disk_image_count++;
	}
	free(line);
	fclose(playlist);
	if (disk_image_count == 0)
		return false;
	disk_image_index = 0;
	disk_ejected = false;
	return disk_get_image_path(0, disk_path, disk_path_size);
}

bool libretro_disk_prepare_content(const char *path) {
	if (!path || !disk_extension(path))
		return false;
	unsigned index = find_disk_image(path);
	if (index >= disk_image_count) {
		if (disk_image_count >= DISK_IMAGE_MAX)
			return false;
		set_image_path(disk_image_count, path);
		disk_image_count++;
		index = disk_image_count - 1;
	}
	disk_image_index = index;
	disk_ejected = false;
	strncpy(disk_base_path, path, sizeof(disk_base_path) - 1);
	disk_base_path[sizeof(disk_base_path) - 1] = '\0';
	disk_mounted_path[0] = '\0';
	disk_patch_mount_safe = false;
	const char *save_directory = libretro_options_save_directory();
	disk_patch_mount_safe =
		save_directory && *save_directory &&
		disk_patch_apply(disk_base_path, save_directory,
				 disk_mounted_path, sizeof(disk_mounted_path));
	if (!disk_patch_mount_safe) {
		fprintf(stderr,
			"[xroar-libretro] Unable to apply disk patch; mounting original content without writeback.\n");
		strncpy(disk_mounted_path, path,
			sizeof(disk_mounted_path) - 1);
		disk_mounted_path[sizeof(disk_mounted_path) - 1] = '\0';
	}
	return true;
}

void libretro_disk_content_loaded(const char *path) {
	if (!path)
		return;
	if (!xroar.vdrive_interface)
		return;

	const char *mounted_path = disk_mounted_path[0] ?
		disk_mounted_path : path;
	struct vdisk *disk = vdrive_disk_in_drive(xroar.vdrive_interface, 0);
	if (!disk) {
		disk = vdisk_load(mounted_path);
		if (!disk)
			return;
		disk->write_back = disk_patch_mount_safe &&
				   libretro_options_disk_write_back();
		disk->write_protect = libretro_options_disk_write_protect();
		vdrive_insert_disk(xroar.vdrive_interface, 0, disk);
		vdisk_unref(disk);
		disk = vdrive_disk_in_drive(xroar.vdrive_interface, 0);
	}
	if (disk) {
		disk->write_back = disk_patch_mount_safe &&
				   libretro_options_disk_write_back();
		disk->write_protect = libretro_options_disk_write_protect();
	}
	if (strcmp(mounted_path, disk_base_path) != 0)
		unlink(mounted_path);
	disk_ejected = false;
}

const char *libretro_disk_mounted_path(void) {
	return disk_mounted_path[0] ? disk_mounted_path : NULL;
}

static bool disk_find_program_internal(const char *path, bool binary,
				       unsigned file_index, char *name,
				       size_t name_size,
				       unsigned *program_count) {
	if (!path)
		return false;
	struct vdisk *disk = vdisk_load(path);
	if (!disk)
		return false;
	if (disk->filetype != FILETYPE_VDK && disk->filetype != FILETYPE_JVC) {
		vdisk_unref(disk);
		return false;
	}
	struct vdisk_ctx *ctx = vdisk_ctx_new(disk);
	if (!ctx) {
		vdisk_unref(disk);
		return false;
	}

	uint8_t sector[256];
	char candidate[13] = {0};
	unsigned file_count = 0;
	bool selected = false;
	for (unsigned sector_id = RSDOS_DIRECTORY_FIRST_SECTOR;
	     sector_id < RSDOS_DIRECTORY_FIRST_SECTOR +
			     RSDOS_DIRECTORY_SECTOR_COUNT;
	     ++sector_id) {
		if (!vdisk_read_sector(ctx, RSDOS_DIRECTORY_TRACK, 0,
				       sector_id, sizeof(sector), sector))
			continue;
		for (unsigned entry_index = 0;
		     entry_index < RSDOS_DIRECTORY_ENTRIES_PER_SECTOR;
		     ++entry_index) {
			const uint8_t *entry =
				sector + entry_index * RSDOS_DIRECTORY_ENTRY_SIZE;
			if (entry[0] == 0 || entry[0] == 0xff ||
			    entry[11] != (binary ? 2 : 0) ||
			    (binary ? (entry[8] != 'B' || entry[9] != 'I' ||
				       entry[10] != 'N') :
				      (entry[8] != 'B' || entry[9] != 'A' ||
				       entry[10] != 'S')))
				continue;
			char filename[13] = {0};
			size_t length = 8;
			while (length > 0 && entry[length - 1] == ' ')
				length--;
			bool valid = length > 0;
			for (size_t i = 0; i < length; ++i) {
				if (entry[i] < 32 || entry[i] > 126 ||
				    entry[i] == '"' || entry[i] == '*' ||
				    entry[i] == '?') {
					valid = false;
					break;
				}
			}
			if (!valid)
				continue;
			memcpy(filename, entry, length);
			const char *extension = binary ? ".BIN" : ".BAS";
			memcpy(filename + length, extension, 5);
			file_count++;
			if (file_index == 0 && file_count == 1)
				memcpy(candidate, filename, sizeof(candidate));
			if (file_index > 0 && file_count == file_index) {
				memcpy(candidate, filename, sizeof(candidate));
				selected = true;
			}
		}
	}
	vdisk_ctx_free(ctx);
	vdisk_unref(disk);
	if (program_count)
		*program_count = file_count;
	if (file_index == 0)
		selected = file_count == 1;
	if (!selected)
		return false;
	if (name) {
		if (strlen(candidate) + 1 > name_size)
			return false;
		memcpy(name, candidate, strlen(candidate) + 1);
	}
	return true;
}

bool libretro_disk_find_program(const char *path, bool binary,
				unsigned file_index, char *name,
				size_t name_size) {
	return name && name_size > 0 &&
	       disk_find_program_internal(path, binary, file_index, name,
					  name_size, NULL);
}

unsigned libretro_disk_count_programs(const char *path, bool binary) {
	unsigned count = 0;
	(void)disk_find_program_internal(path, binary, 0, NULL, 0, &count);
	return count;
}

void libretro_disk_save_patches(void) {
	if (!xroar.vdrive_interface)
		return;
	for (unsigned drive = 0; drive < VDRIVE_MAX_DRIVES; ++drive) {
		struct vdisk *disk =
			vdrive_disk_in_drive(xroar.vdrive_interface, drive);
		if (disk) {
			(void)save_disk_patch(disk);
			disk->write_back = false;
		}
	}
}

void libretro_disk_apply_options(void) {
	if (!xroar.vdrive_interface)
		return;
	bool write_back = disk_patch_mount_safe &&
			  libretro_options_disk_write_back();
	bool write_protect = libretro_options_disk_write_protect();
	for (unsigned drive = 0; drive < VDRIVE_MAX_DRIVES; ++drive) {
		struct vdisk *disk = vdrive_disk_in_drive(xroar.vdrive_interface, drive);
		if (disk) {
			disk->write_back = write_back;
			disk->write_protect = write_protect;
		}
	}
}
