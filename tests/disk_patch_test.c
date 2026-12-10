/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "disk_patch.h"

static bool write_bytes(const char *path, const uint8_t *data, size_t size) {
	FILE *file = fopen(path, "wb");
	if (!file)
		return false;
	bool success = fwrite(data, 1, size, file) == size &&
		       fclose(file) == 0;
	return success;
}

static bool read_bytes(const char *path, uint8_t **data, size_t *size) {
	FILE *file = fopen(path, "rb");
	if (!file)
		return false;
	if (fseek(file, 0, SEEK_END) != 0) {
		fclose(file);
		return false;
	}
	long length = ftell(file);
	rewind(file);
	uint8_t *buffer = malloc((size_t)length);
	if (!buffer) {
		fclose(file);
		return false;
	}
	bool success = (size_t)length == fread(buffer, 1, (size_t)length, file);
	fclose(file);
	if (!success) {
		free(buffer);
		return false;
	}
	*data = buffer;
	*size = (size_t)length;
	return true;
}

int main(void) {
	char directory_template[] = "/tmp/librexroar-disk-patch-test-XXXXXX";
	char *directory = mkdtemp(directory_template);
	if (!directory) {
		fprintf(stderr, "could not create patch test directory\n");
		return 1;
	}

	char base_path[512];
	char target_path[512];
	char second_target_path[512];
	char mounted_path[512];
	snprintf(base_path, sizeof(base_path), "%s/game.dsk", directory);
	snprintf(target_path, sizeof(target_path), "%s/current.dsk", directory);
	snprintf(second_target_path, sizeof(second_target_path),
		 "%s/current2.dsk", directory);

	char same_directory[4096];
	char other_directory[4096];
	snprintf(same_directory, sizeof(same_directory), "%s/same", directory);
	snprintf(other_directory, sizeof(other_directory), "%s/other", directory);
	if (mkdir(same_directory, 0700) != 0 ||
	    mkdir(other_directory, 0700) != 0) {
		fprintf(stderr, "could not create hash test directories\n");
		return 1;
	}
	char same_base[4096];
	char other_base[4096];
	size_t same_directory_length = strlen(same_directory);
	size_t other_directory_length = strlen(other_directory);
	memcpy(same_base, same_directory, same_directory_length);
	memcpy(same_base + same_directory_length, "/game.dsk", 10);
	memcpy(other_base, other_directory, other_directory_length);
	memcpy(other_base + other_directory_length, "/game.dsk", 10);
	const uint8_t base[] = "ABCDEFGHIJKLMNOPQRST";
	uint8_t changed_base[sizeof(base)];
	memcpy(changed_base, base, sizeof(base));
	memcpy(changed_base + 8, "zzzz", 4);
	if (!write_bytes(same_base, base, sizeof(base)) ||
	    !write_bytes(other_base, changed_base, sizeof(changed_base)) ||
	    !write_bytes(base_path, base, sizeof(base))) {
		fprintf(stderr, "could not create hash test files\n");
		return 1;
	}
	char same_patch_path[512];
	char changed_patch_path[512];
	char root_patch_path[512];
	if (!disk_patch_save_path(directory, same_base,
				  same_patch_path, sizeof(same_patch_path)) ||
	    !disk_patch_save_path(directory, other_base,
				  changed_patch_path,
				  sizeof(changed_patch_path)) ||
	    !disk_patch_save_path(directory, base_path,
				  root_patch_path,
				  sizeof(root_patch_path))) {
		fprintf(stderr, "could not derive disk patch names\n");
		return 1;
	}
	if (strcmp(same_patch_path, changed_patch_path) != 0 ||
	    strcmp(same_patch_path, root_patch_path) != 0 ||
	    strstr(same_patch_path, ".lrxpatch") == NULL) {
		fprintf(stderr, "disk patch names do not use the filename-based format\n");
		return 1;
	}

	uint8_t target[sizeof(base)];
	memcpy(target, base, sizeof(base));
	memcpy(target + 4, "1234", 4);
	memcpy(target + 16, "ZZ", 2);

	if (!write_bytes(base_path, base, sizeof(base)) ||
	    !write_bytes(target_path, target, sizeof(target)) ||
	    !disk_patch_write(base_path, directory, target_path)) {
		fprintf(stderr, "could not write first disk patch\n");
		return 1;
	}
	if (!disk_patch_apply(base_path, directory,
			      mounted_path, sizeof(mounted_path))) {
		fprintf(stderr, "could not apply first disk patch\n");
		return 1;
	}
	uint8_t *mounted = NULL;
	size_t mounted_size = 0;
	if (!read_bytes(mounted_path, &mounted, &mounted_size) ||
	    mounted_size != sizeof(target) ||
	    memcmp(mounted, target, sizeof(target)) != 0) {
		fprintf(stderr, "first disk patch did not reproduce target\n");
		free(mounted);
		return 1;
	}
	free(mounted);
	unlink(mounted_path);

	uint8_t second_target[sizeof(base) - 3];
	memcpy(second_target, base, 2);
	memcpy(second_target + 2, "XY", 2);
	memcpy(second_target + 4, base + 5, sizeof(second_target) - 4);
	if (!write_bytes(second_target_path, second_target,
			 sizeof(second_target)) ||
	    !disk_patch_write(base_path, directory, second_target_path)) {
		fprintf(stderr, "could not write second disk patch\n");
		return 1;
	}
	if (!disk_patch_apply(base_path, directory,
			      mounted_path, sizeof(mounted_path))) {
		fprintf(stderr, "could not apply second disk patch\n");
		return 1;
	}
	mounted = NULL;
	mounted_size = 0;
	if (!read_bytes(mounted_path, &mounted, &mounted_size) ||
	    mounted_size != sizeof(second_target) ||
	    memcmp(mounted, second_target, sizeof(second_target)) != 0) {
		fprintf(stderr, "second disk patch did not replace first patch\n");
		free(mounted);
		return 1;
	}
	free(mounted);
	unlink(mounted_path);
	unlink(second_target_path);
	unlink(target_path);

	char patch_path[512];
	if (!disk_patch_save_path(directory, base_path,
				  patch_path, sizeof(patch_path)))
		return 1;
	unlink(patch_path);
	unlink(base_path);
	unlink(same_base);
	unlink(other_base);
	rmdir(same_directory);
	rmdir(other_directory);
	rmdir(directory);
	return 0;
}
