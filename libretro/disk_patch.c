/* SPDX-License-Identifier: GPL-3.0-only */
/* Produces and applies offset-based diffs between disk images and base content. */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "disk_patch.h"

#define DISK_PATCH_MAGIC "LXRPATCH1"
#define DISK_PATCH_HEADER_SIZE 32u
#define DISK_PATCH_RECORD_SIZE 24u
#define DISK_PATCH_MAX_SIZE (128u * 1024u * 1024u)

static bool read_file(const char *path, uint8_t **data, size_t *size);

static void store_u32_le(uint8_t *data, uint32_t value) {
	data[0] = (uint8_t)value;
	data[1] = (uint8_t)(value >> 8);
	data[2] = (uint8_t)(value >> 16);
	data[3] = (uint8_t)(value >> 24);
}

static void store_u64_le(uint8_t *data, uint64_t value) {
	for (unsigned i = 0; i < 8; ++i)
		data[i] = (uint8_t)(value >> (i * 8));
}

static uint32_t load_u32_le(const uint8_t *data) {
	return (uint32_t)data[0] |
	       (uint32_t)data[1] << 8 |
	       (uint32_t)data[2] << 16 |
	       (uint32_t)data[3] << 24;
}

static uint64_t load_u64_le(const uint8_t *data) {
	uint64_t value = 0;
	for (unsigned i = 0; i < 8; ++i)
		value |= (uint64_t)data[i] << (i * 8);
	return value;
}

static const char *base_name(const char *path) {
	const char *name = strrchr(path, '/');
	return name ? name + 1 : path;
}

bool disk_patch_save_path(const char *save_directory, const char *base_path,
			  char *path, size_t path_size) {
	if (!save_directory || !*save_directory || !base_path || !path ||
	    path_size == 0)
		return false;
	const char *name = base_name(base_path);
	int written = snprintf(path, path_size, "%s/%s.lrxpatch",
			       save_directory, name);
	return written >= 0 && (size_t)written < path_size;
}

static bool read_file(const char *path, uint8_t **data, size_t *size) {
	FILE *file = fopen(path, "rb");
	if (!file)
		return false;
	if (fseek(file, 0, SEEK_END) != 0) {
		fclose(file);
		return false;
	}
	long length = ftell(file);
	if (length < 0 || (unsigned long)length > DISK_PATCH_MAX_SIZE) {
		fclose(file);
		return false;
	}
	rewind(file);
	uint8_t *buffer = malloc((size_t)length + 1);
	if (!buffer) {
		fclose(file);
		return false;
	}
	if ((size_t)length != fread(buffer, 1, (size_t)length, file)) {
		free(buffer);
		fclose(file);
		return false;
	}
	buffer[length] = 0;
	fclose(file);
	*data = buffer;
	*size = (size_t)length;
	return true;
}

static bool write_file_atomic(const char *path, const uint8_t *data, size_t size) {
	size_t length = strlen(path);
	char *temporary = malloc(length + 16);
	if (!temporary)
		return false;
	snprintf(temporary, length + 16, "%s.tmpXXXXXX", path);
	int fd = mkstemp(temporary);
	if (fd < 0) {
		free(temporary);
		return false;
	}
	FILE *file = fdopen(fd, "wb");
	bool success = file != NULL;
	if (file) {
		success = fwrite(data, 1, size, file) == size &&
			  fflush(file) == 0 &&
			  fclose(file) == 0;
	}
	if (success)
		success = rename(temporary, path) == 0;
	if (!success)
		unlink(temporary);
	free(temporary);
	return success;
}

struct disk_patch_record {
	uint64_t base_offset;
	uint64_t base_length;
	const uint8_t *replacement;
	uint64_t replacement_length;
};

static bool diff_ranges(const uint8_t *base, size_t base_size,
			const uint8_t *target, size_t target_size,
			struct disk_patch_record **records_out,
			uint32_t *record_count_out) {
	struct disk_patch_record *records = NULL;
	uint32_t record_count = 0;
	uint32_t record_capacity = 0;

	if (base_size == target_size) {
		size_t offset = 0;
		while (offset < base_size) {
			while (offset < base_size &&
			       base[offset] == target[offset])
				offset++;
			size_t start = offset;
			while (offset < base_size &&
			       base[offset] != target[offset])
				offset++;
			if (offset == start)
				continue;
			if (record_count == record_capacity) {
				uint32_t new_capacity = record_capacity ? record_capacity * 2 : 64;
				struct disk_patch_record *new_records =
					realloc(records, new_capacity * sizeof(*records));
				if (!new_records) {
					free(records);
					return false;
				}
				records = new_records;
				record_capacity = new_capacity;
			}
			records[record_count++] = (struct disk_patch_record){
				.base_offset = start,
				.base_length = offset - start,
				.replacement = target + start,
				.replacement_length = offset - start,
			};
		}
	} else {
		size_t prefix = 0;
		size_t min_size = base_size < target_size ? base_size : target_size;
		while (prefix < min_size &&
		       base[prefix] == target[prefix])
			prefix++;
		size_t suffix = 0;
		while (suffix + prefix < min_size &&
		       base[base_size - suffix - 1] ==
		       target[target_size - suffix - 1])
			suffix++;
		if (prefix + suffix < base_size || prefix + suffix < target_size) {
			uint64_t base_length = base_size - prefix - suffix;
			uint64_t target_length = target_size - prefix - suffix;
			records = malloc(sizeof(*records));
			if (!records)
				return false;
			record_count = 1;
			record_capacity = 1;
			records[0] = (struct disk_patch_record){
				.base_offset = prefix,
				.base_length = base_length,
				.replacement = target + prefix,
				.replacement_length = target_length,
			};
		}
	}

	*records_out = records;
	*record_count_out = record_count;
	return true;
}

bool disk_patch_write(const char *base_path, const char *save_directory,
		      const char *current_path) {
	if (!base_path || !save_directory || !current_path)
		return false;
	uint8_t *base = NULL;
	uint8_t *target = NULL;
	size_t base_size = 0;
	size_t target_size = 0;
	if (!read_file(base_path, &base, &base_size) ||
	    !read_file(current_path, &target, &target_size)) {
		free(base);
		free(target);
		return false;
	}

	struct disk_patch_record *records = NULL;
	uint32_t record_count = 0;
	if (!diff_ranges(base, base_size, target, target_size,
			 &records, &record_count)) {
		free(base);
		free(target);
		return false;
	}

	size_t patch_size = DISK_PATCH_HEADER_SIZE;
	for (uint32_t i = 0; i < record_count; ++i)
		patch_size += DISK_PATCH_RECORD_SIZE +
			      (size_t)records[i].replacement_length;
	uint8_t *patch = calloc(1, patch_size);
	if (!patch) {
		free(records);
		free(base);
		free(target);
		return false;
	}
	memcpy(patch, DISK_PATCH_MAGIC, 8);
	store_u64_le(patch + 8, base_size);
	store_u64_le(patch + 16, target_size);
	store_u32_le(patch + 24, record_count);

	size_t output_offset = DISK_PATCH_HEADER_SIZE;
	for (uint32_t i = 0; i < record_count; ++i) {
		uint8_t *record = patch + output_offset;
		store_u64_le(record, records[i].base_offset);
		store_u64_le(record + 8, records[i].base_length);
		store_u64_le(record + 16, records[i].replacement_length);
		output_offset += DISK_PATCH_RECORD_SIZE;
		memcpy(patch + output_offset,
		       records[i].replacement,
		       (size_t)records[i].replacement_length);
		output_offset += (size_t)records[i].replacement_length;
	}

	char patch_path[4096];
	bool success = disk_patch_save_path(save_directory, base_path,
					    patch_path, sizeof(patch_path)) &&
		       write_file_atomic(patch_path, patch, patch_size);
	free(patch);
	free(records);
	free(base);
	free(target);
	return success;
}

bool disk_patch_apply(const char *base_path, const char *save_directory,
		      char *mounted_path, size_t mounted_path_size) {
	if (!base_path || !save_directory || !mounted_path ||
	    mounted_path_size == 0)
		return false;

	char patch_path[4096];
	bool have_save_directory = save_directory && *save_directory;
	if (have_save_directory &&
	    !disk_patch_save_path(save_directory, base_path,
				  patch_path, sizeof(patch_path)))
		return false;

	uint8_t *base = NULL;
	uint8_t *patch = NULL;
	size_t base_size = 0;
	size_t patch_size = 0;
	if (!read_file(base_path, &base, &base_size))
		return false;
	if (!have_save_directory ||
	    !read_file(patch_path, &patch, &patch_size)) {
		patch = NULL;
		patch_size = 0;
	}

	uint64_t patched_size = base_size;
	uint32_t record_count = 0;
	if (patch) {
		if (patch_size < DISK_PATCH_HEADER_SIZE ||
		    memcmp(patch, DISK_PATCH_MAGIC, 8) != 0 ||
		    load_u64_le(patch + 8) != base_size ||
		    load_u64_le(patch + 16) > DISK_PATCH_MAX_SIZE) {
			free(patch);
			free(base);
			return false;
		}
		patched_size = load_u64_le(patch + 16);
		record_count = load_u32_le(patch + 24);
	}
	uint8_t *mounted = malloc((size_t)patched_size + 1);
	if (!mounted) {
		free(patch);
		free(base);
		return false;
	}
	size_t mounted_length = 0;
	size_t patch_offset = DISK_PATCH_HEADER_SIZE;
	size_t base_offset = 0;
	bool success = true;

	for (uint32_t i = 0; i < record_count; ++i) {
		if (patch_offset + DISK_PATCH_RECORD_SIZE > patch_size) {
			success = false;
			break;
		}
		uint64_t record_base_offset = load_u64_le(patch + patch_offset);
		uint64_t record_base_length =
			load_u64_le(patch + patch_offset + 8);
		uint64_t replacement_length =
			load_u64_le(patch + patch_offset + 16);
		patch_offset += DISK_PATCH_RECORD_SIZE;
		if (record_base_offset < base_offset ||
		    record_base_offset > base_size ||
		    record_base_length > base_size - record_base_offset ||
		    replacement_length > DISK_PATCH_MAX_SIZE ||
		    patch_offset + replacement_length > patch_size) {
			success = false;
			break;
		}
		size_t gap = (size_t)(record_base_offset - base_offset);
		if (mounted_length + gap > patched_size) {
			success = false;
			break;
		}
		memcpy(mounted + mounted_length,
		       base + base_offset, gap);
		mounted_length += gap;
		if (mounted_length + replacement_length > patched_size) {
			success = false;
			break;
		}
		memcpy(mounted + mounted_length,
		       patch + patch_offset, (size_t)replacement_length);
		mounted_length += (size_t)replacement_length;
		patch_offset += (size_t)replacement_length;
		base_offset = (size_t)record_base_offset +
			      (size_t)record_base_length;
	}
	if (success && base_offset <= base_size &&
	    mounted_length + (base_size - base_offset) <= patched_size) {
		memcpy(mounted + mounted_length,
		       base + base_offset, base_size - base_offset);
		mounted_length += base_size - base_offset;
	}
	if (success && mounted_length != patched_size)
		success = false;

	if (success) {
		const char *extension = strrchr(base_path, '.');
		char template_path[4096];
		int suffix_length = 0;
		if (extension)
			suffix_length = snprintf(template_path, sizeof(template_path),
						 "/tmp/librexroar-disk-XXXXXX%s",
						 extension);
		else
			suffix_length = snprintf(template_path, sizeof(template_path),
						 "/tmp/librexroar-disk-XXXXXX");
		if (suffix_length >= 0 &&
		    (size_t)suffix_length < sizeof(template_path)) {
			int fd = extension ?
				mkstemps(template_path, (int)strlen(extension)) :
				mkstemp(template_path);
			if (fd >= 0) {
				FILE *file = fdopen(fd, "wb");
				if (file &&
				    fwrite(mounted, 1, mounted_length, file) ==
				    mounted_length &&
				    fflush(file) == 0 &&
				    fclose(file) == 0) {
					int mounted_length_written =
						snprintf(mounted_path,
							 mounted_path_size,
							 "%s", template_path);
					if (mounted_length_written >= 0 &&
					    (size_t)mounted_length_written <
					    mounted_path_size) {
						success = true;
					} else {
						success = false;
						unlink(template_path);
					}
				} else {
					if (file)
						fclose(file);
					unlink(template_path);
					success = false;
				}
			} else {
				success = false;
			}
		} else {
			success = false;
		}
	}
	free(mounted);
	free(patch);
	free(base);
	return success;
}
