#include "esp_log.h"
#include "esp_err.h"

inline void try_or_print_fn(const char* func, esp_err_t err) {
	if (err != ESP_OK) {
		ESP_LOGE(func, "Failed command, error code: %d\n", err);
	}
}

// Uses the calling function's name as an argument
#define TRY_OR_PRINT(...) try_or_print_fn(__FUNCTION__, __VA_ARGS__)

inline static void format_addr(char *addr_str, uint8_t addr[]) {
	sprintf(addr_str, "%02X:%02X:%02X:%02X:%02X:%02X", addr[0], addr[1],
			addr[2], addr[3], addr[4], addr[5]);
}
