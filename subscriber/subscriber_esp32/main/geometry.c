#include "geometry.h"
#include "fonts.h"

#include "esp_log.h"

extern const unsigned char font_bin[];

void set_pixel(unsigned char* buffer, unsigned int x, unsigned int y, unsigned char val) {
	// Ordinarily writes from top to bottom, left to right, big endian
	const unsigned int byte_index = x * (128 / 8) + (y / 8);
	const unsigned int bit_index = 7 - (y % 8);

	if (byte_index> 128 * 296 / 8) {
		ESP_LOGW("geometry.c", "Attempted drawing pixel out of bounds, (%d, %d)", x, y);
		return;
	}
	if (val == 1) {
		buffer[byte_index] |= 1 << bit_index;
	} else if (val == 0) {
		buffer[byte_index] &= ~(1 << bit_index);
	}
}

void draw_rect(unsigned char* buffer, unsigned int x, unsigned int y, unsigned int w, unsigned int h, unsigned char val) {
	for (unsigned int i = x; i < x + w; ++i) {
		for (unsigned int j = y; j < y + h; ++j) {
			set_pixel(buffer, i, j, val);
		}
	}
}

// Returns width of the letter
int draw_char(unsigned char* buffer, unsigned int x, unsigned int y, char c) {

	static unsigned char map_initialized = 0;
	if (map_initialized != 1) {
		ESP_LOGI("geometry", "Populating map");
		populate_map();
		ESP_LOGI("geometry", "Populated map");
		map_initialized = 1;
	}

	if (c > 127) {
		ESP_LOGW("geometry.c", "Tried to print out of range character %d, returning", (int)c);
		return 0;
	}

	struct Letter* letter = &map[(int)c];
	const unsigned char* bytes = &font_bin[letter->offset];
	unsigned int bit_index = 0;

	for (int row = 0; row < letter->rows; ++row) {
		for (int col = 0; col < letter->width; ++col) {
			if (bit_index / 8 > letter->size + 1) {
				ESP_LOGW("geometry.c", "SIZE REACHED %d", bit_index);
				return letter->width;
			}
			unsigned char val = bytes[bit_index / 8] >> (7 - (bit_index % 8));
			val &= 0x01;
			set_pixel(buffer, x + col, y + row, (val ? 0 : 1));
			++bit_index;
		}
		bit_index -= 1;
		bit_index += 16 - (bit_index % 16); // Aligns to the next 2 byte
	}

	return letter->width;
}

void draw_string(unsigned char* buffer, unsigned int x, unsigned int y, const char* str) {
	// Unsafe because relies on null termination

	while (*str != '\0') {
		int width = draw_char(buffer, x, y, *str);
		x += width + 2;
		str += 1;
	}
}
