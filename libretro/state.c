/* SPDX-License-Identifier: GPL-3.0-only */
/* Owns save-state serialization, integrity checks, and snapshot files. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "libretro_internal.h"
#include "src/snapshot.h"
#include "src/xroar.h"

#define STATE_SNAPSHOT_MAX (8u * 1024u * 1024u)
#define STATE_HEADER_SIZE 20u
#define STATE_BUFFER_SIZE (STATE_HEADER_SIZE + STATE_SNAPSHOT_MAX)

static const uint8_t state_magic[8] = { 'X', 'R', 'L', 'R', 'S', 'T', '0', '1' };

static uint32_t state_crc32(const uint8_t *data, size_t size) {
	uint32_t crc = UINT32_MAX;
	for (size_t i = 0; i < size; ++i) {
		crc ^= data[i];
		for (unsigned bit = 0; bit < 8; ++bit)
			crc = (crc >> 1) ^ (0xedb88320u & (uint32_t)-(int32_t)(crc & 1));
	}
	return ~crc;
}

static char *state_tempfile(void) {
	char *path = strdup("/tmp/xroar-libretro-state-XXXXXX");
	if (!path)
		return NULL;
	int fd = mkstemp(path);
	if (fd < 0) {
		free(path);
		return NULL;
	}
	close(fd);
	return path;
}

size_t retro_serialize_size(void) {
	return STATE_BUFFER_SIZE;
}

bool retro_serialize(void *data, size_t size) {
	if (!xroar.machine || !data || size < STATE_BUFFER_SIZE)
		return false;
	char *path = state_tempfile();
	if (!path)
		return false;
	int result = write_snapshot(path);
	FILE *snapshot = result == 0 ? fopen(path, "rb") : NULL;
	bool success = false;
	if (snapshot && fseek(snapshot, 0, SEEK_END) == 0) {
		long snapshot_size = ftell(snapshot);
		if (snapshot_size >= 0 && (unsigned long)snapshot_size <= STATE_SNAPSHOT_MAX &&
		    fseek(snapshot, 0, SEEK_SET) == 0) {
			uint8_t *state = data;
			memset(state, 0, STATE_BUFFER_SIZE);
			memcpy(state, state_magic, sizeof(state_magic));
			uint64_t length = (uint64_t)snapshot_size;
			for (unsigned i = 0; i < 8; ++i)
				state[8 + i] = (uint8_t)(length >> (i * 8));
			success = fread(state + STATE_HEADER_SIZE, 1, (size_t)snapshot_size, snapshot) ==
				  (size_t)snapshot_size;
			if (success) {
				uint32_t checksum = state_crc32(state + STATE_HEADER_SIZE,
								(size_t)snapshot_size);
				for (unsigned i = 0; i < 4; ++i)
					state[16 + i] = (uint8_t)(checksum >> (i * 8));
			}
		}
	}
	if (snapshot)
		fclose(snapshot);
	unlink(path);
	free(path);
	return success;
}

bool retro_unserialize(const void *data, size_t size) {
	if (!xroar.machine || !data || size < STATE_BUFFER_SIZE)
		return false;
	const uint8_t *state = data;
	if (memcmp(state, state_magic, sizeof(state_magic)) != 0)
		return false;
	uint64_t length = 0;
	for (unsigned i = 0; i < 8; ++i)
		length |= (uint64_t)state[8 + i] << (i * 8);
	if (length == 0 || length > STATE_SNAPSHOT_MAX)
		return false;
	uint32_t stored_checksum = 0;
	for (unsigned i = 0; i < 4; ++i)
		stored_checksum |= (uint32_t)state[16 + i] << (i * 8);
	if (state_crc32(state + STATE_HEADER_SIZE, (size_t)length) != stored_checksum)
		return false;
	char *path = state_tempfile();
	if (!path)
		return false;
	FILE *snapshot = fopen(path, "wb");
	bool success = snapshot != NULL;
	if (snapshot) {
		success = fwrite(state + STATE_HEADER_SIZE, 1, (size_t)length, snapshot) == length;
		if (fclose(snapshot) != 0)
			success = false;
	}
	if (success)
		success = read_snapshot(path) == 0;
	unlink(path);
	free(path);
	if (success)
		libretro_audio_clear();
	return success;
}
