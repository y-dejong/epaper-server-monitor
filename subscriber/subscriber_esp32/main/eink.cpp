#include "driver/gpio.h"
#include "driver/spi_master.h"

#include "esp_log.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "util.hpp"

// Page 21, https://resource.heltec.cn/download/HT-VME290/DEPG0290BNS800F6_V2.1.pdf
static constexpr uint16_t SPI_NUM = 2;
static constexpr gpio_num_t MOSI_PIN = GPIO_NUM_1;
static constexpr gpio_num_t MISO_PIN = GPIO_NUM_NC; // Not connected
static constexpr gpio_num_t SCLK_PIN = GPIO_NUM_2;
static constexpr gpio_num_t CS_PIN = GPIO_NUM_3;
static constexpr gpio_num_t DC_PIN = GPIO_NUM_4;
static constexpr gpio_num_t RST_PIN = GPIO_NUM_5;
static constexpr gpio_num_t BUSY_PIN = GPIO_NUM_6;
static constexpr gpio_num_t Ve_CTL_PIN = GPIO_NUM_18;

static constexpr uint32_t SPI_FREQ = 1'000'000;

static spi_device_handle_t eink_spi = nullptr;
static bool eink_is_on = false;

enum class DisplayMode {
	None,
	Full,
	Fast
};
static DisplayMode mode = DisplayMode::None;

#ifdef __cplusplus
extern "C" {
#endif

void eink_setup() {
	esp_err_t err;

	// ** Set up gpio ** //
	TRY_OR_PRINT(gpio_set_direction(DC_PIN, GPIO_MODE_OUTPUT));
	TRY_OR_PRINT(gpio_set_direction(RST_PIN, GPIO_MODE_OUTPUT));
	TRY_OR_PRINT(gpio_set_direction(BUSY_PIN, GPIO_MODE_INPUT));
	TRY_OR_PRINT(gpio_set_direction(Ve_CTL_PIN, GPIO_MODE_OUTPUT));

	// Set up master (host)
	const spi_bus_config_t bus_config {
		.mosi_io_num = MOSI_PIN,
		.miso_io_num = MISO_PIN,
		.sclk_io_num = SCLK_PIN,
		.quadwp_io_num = GPIO_NUM_NC, // Not connected
		.quadhd_io_num = GPIO_NUM_NC, // Not connected
		.max_transfer_sz = 4092,
	};
	err = spi_bus_initialize(SPI2_HOST, &bus_config, SPI_DMA_CH_AUTO);
	if (err != ESP_OK) {
		ESP_LOGE(__FUNCTION__, "eink_setup(): Couldn't initialize SPI bus: %d\n", err);
	}

	// Set up slave (device)
	const spi_device_interface_config_t slave_config {
		.mode = 0,
		.clock_speed_hz = SPI_FREQ, // in Hz
		.spics_io_num = CS_PIN,
		.queue_size = 2,
	};

	err = spi_bus_add_device(SPI2_HOST, &slave_config, &eink_spi);
	if (err != ESP_OK) {
		ESP_LOGE(__FUNCTION__, "Couldn't initialize SPI slave device: %d\n", err);
	}
}

void eink_boot() {
	if (eink_spi == nullptr) {
		ESP_LOGE(__FUNCTION__, "E-Ink display not initialized! Run eink_setup() first\n");
		return;
	}

	if (eink_is_on) {
		ESP_LOGW(__FUNCTION__, "Already on\n");
		return;
	}

	// Power on
	gpio_set_level(Ve_CTL_PIN, 1);
	vTaskDelay(10);

	// Hardware reset
	gpio_set_level(RST_PIN, 0);
	vTaskDelay(1);
	gpio_set_level(RST_PIN, 1);

	while(gpio_get_level(BUSY_PIN));

	// Software reset
	spi_transaction_t transaction{};
	TRY_OR_PRINT(spi_device_acquire_bus(eink_spi, portMAX_DELAY));

	gpio_set_level(DC_PIN, 0);
	transaction.flags = SPI_TRANS_USE_TXDATA;
	transaction.length = 8;
	transaction.tx_data[0] = 0x12;
	TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

	while(gpio_get_level(BUSY_PIN)) {
		vTaskDelay(10);
	};
	printf("Done software reset\n");

	// Set data entry mode to left-to-right, top-to-bottom
	/*gpio_set_level(DC_PIN, 0);
	  transaction.flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_CS_KEEP_ACTIVE;
	  transaction.length = 8;
	  transaction.tx_data[0] = 0x11;
	  TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

  gpio_set_level(DC_PIN, 1);
  transaction.flags = SPI_TRANS_USE_TXDATA;
  transaction.tx_data[0] = 0x03;
  TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

  gpio_set_level(DC_PIN, 0);*/

	spi_device_release_bus(eink_spi);

	eink_is_on = true;
	mode = DisplayMode::None;
}

void eink_shutdown() {

	if (eink_spi == nullptr) {
		ESP_LOGE(__FUNCTION__, "E-Ink display not initialized!\n");
		return;
	}

	if (!eink_is_on) {
		ESP_LOGW(__FUNCTION__, "E-Ink already off\n");
		return;
	}

	spi_transaction_t transaction{};
	transaction.length = 8;

	// Deep sleep & power off
	gpio_set_level(DC_PIN, 0); // Command mode
	spi_device_acquire_bus(eink_spi, portMAX_DELAY);
	transaction.tx_data[0] = 0x10;
	transaction.flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_CS_KEEP_ACTIVE;
	spi_device_polling_transmit(eink_spi, &transaction);

	transaction.flags = SPI_TRANS_USE_TXDATA;
	transaction.tx_data[0] = 0x01;
	gpio_set_level(DC_PIN, 1);
	spi_device_polling_transmit(eink_spi, &transaction);
	spi_device_release_bus(eink_spi);

	gpio_set_level(DC_PIN, 0); // Command mode

	vTaskDelay(1);
	gpio_set_level(Ve_CTL_PIN, 0);

	eink_is_on = false;
}

void eink_display(const unsigned char* buffer) {

	if (eink_spi == nullptr) {
		ESP_LOGE(__FUNCTION__, "E-Ink display not initialized!\n");
		return;
	}

	if (!eink_is_on) {
		ESP_LOGE(__FUNCTION__, "E-ink display not on! Run eink_boot() first\n");
		return;
	}

	spi_transaction_t transaction{};
	TRY_OR_PRINT(spi_device_acquire_bus(eink_spi, portMAX_DELAY));

	transaction.length = 8;

	// Ensure display mode is full
	if (mode != DisplayMode::Full) {
		gpio_set_level(DC_PIN, 0);
		transaction.flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_CS_KEEP_ACTIVE;
		transaction.tx_data[0] = 0x22; // Set display mode command
		TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

		gpio_set_level(DC_PIN, 1);
		transaction.flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_CS_KEEP_ACTIVE;
		transaction.tx_data[0] = 0xf7; // clock, osc, display mode 1
		TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

		mode = DisplayMode::Full;
	}

	//Upload image command
	gpio_set_level(DC_PIN, 0); // Command mode
	transaction.flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_CS_KEEP_ACTIVE;
	transaction.tx_data[0] = 0x24;
	TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

	// Send image data
	gpio_set_level(DC_PIN, 1); // Data mode
	transaction.flags = SPI_TRANS_CS_KEEP_ACTIVE;
	transaction.length = 4088;
	transaction.tx_buffer = buffer;
	uint32_t remaining_bits = 4736 * 8; // 4736 * 8 is the screen size
	while (remaining_bits > 4088) {
		TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));
		transaction.tx_buffer += 4088 / 8;
		remaining_bits -= 4088;
	}

	// Send last few bytes of data
	transaction.flags = 0;
	transaction.length = remaining_bits;
	spi_device_polling_transmit(eink_spi, &transaction);

	// refresh display
	gpio_set_level(DC_PIN, 0);
	transaction.flags = SPI_TRANS_USE_TXDATA;
	transaction.tx_data[0] = 0x20;
	transaction.length = 8;
	spi_device_polling_transmit(eink_spi, &transaction);
	spi_device_release_bus(eink_spi);

	while(gpio_get_level(BUSY_PIN));
}

void eink_write_image(const unsigned char* buffer) {
	if (eink_spi == nullptr) {
		ESP_LOGE(__FUNCTION__, "E-Ink display not initialized!\n");
		return;
	}

	if (!eink_is_on) {
		ESP_LOGE(__FUNCTION__, "E-ink display not on! Run eink_boot() first\n");
		return;
	}

	spi_transaction_t transaction{};
	TRY_OR_PRINT(spi_device_acquire_bus(eink_spi, portMAX_DELAY));

	gpio_set_level(DC_PIN, 0);
	transaction.length = 8;
	transaction.flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_CS_KEEP_ACTIVE;
	transaction.tx_data[0] = 0x24; // New image command
	TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

	// Send image data
	gpio_set_level(DC_PIN, 1); // Data mode
	transaction.flags = SPI_TRANS_CS_KEEP_ACTIVE;
	transaction.length = 4088;
	transaction.tx_buffer = buffer;
	uint32_t remaining_bits = 4736 * 8; // 4736 * 8 is the screen size
	while (remaining_bits > 4088) {
		TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));
		transaction.tx_buffer += 4088 / 8;
		remaining_bits -= 4088;
	}

	// Send last few bytes of data
	transaction.flags = 0;
	transaction.length = remaining_bits;
	spi_device_polling_transmit(eink_spi, &transaction);

	spi_device_release_bus(eink_spi);

}

void eink_write_old_image(const unsigned char* buffer) {
	if (eink_spi == nullptr) {
		ESP_LOGE(__FUNCTION__, "E-Ink display not initialized!\n");
		return;
	}

	if (!eink_is_on) {
		ESP_LOGE(__FUNCTION__, "E-ink display not on! Run eink_boot() first\n");
		return;
	}

	spi_transaction_t transaction{};
	TRY_OR_PRINT(spi_device_acquire_bus(eink_spi, portMAX_DELAY));

	gpio_set_level(DC_PIN, 0);
	transaction.length = 8;
	transaction.flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_CS_KEEP_ACTIVE;
	transaction.tx_data[0] = 0x26; // Old image command
	TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

	// Send image data
	gpio_set_level(DC_PIN, 1); // Data mode
	transaction.flags = SPI_TRANS_CS_KEEP_ACTIVE;
	transaction.length = 4088;
	transaction.tx_buffer = buffer;
	uint32_t remaining_bits = 4736 * 8; // 4736 * 8 is the screen size
	while (remaining_bits > 4088) {
		TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));
		transaction.tx_buffer += 4088 / 8;
		remaining_bits -= 4088;
	}

	// Send last few bytes of data
	transaction.flags = 0;
	transaction.length = remaining_bits;
	spi_device_polling_transmit(eink_spi, &transaction);

	// Send NOP (not sure why but meshtastic does it)
	gpio_set_level(DC_PIN, 0);
	transaction.flags = SPI_TRANS_USE_TXDATA;
	transaction.length = 8;
	transaction.tx_data[0] = 0x7f;
	TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

	spi_device_release_bus(eink_spi);
}


// Taken from meshtastic's fork of GxEPD2
constexpr static unsigned char lut_partial[153] = {

	// 1	 2	   3	 4
	0x40, 0x00, 0x40, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // B2B (Existing black pixels)
	0x00, 0x80, 0x80, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // B2W (New white pixels)
	0x00, 0x40, 0x40, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // W2B (New black pixels)
	0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // W2W (Existing white pixels)
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // VCOM

	0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,			 // 1. Tap existing black pixels back into place
	0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,			 // 2. Move new pixels
	0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,			 // 3. New pixels, and also existing black pixels
	0x02, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00,			 // 4. All pixels, then cooldown
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,			 //
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,			 //
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,			 //
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,			 //
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,			 //
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,			 //
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,			 //
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,			 //
	0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x00, 0x00, 0x00 //

};

void eink_display_fast() {


	if (eink_spi == nullptr) {
		ESP_LOGE(__FUNCTION__, "E-Ink display not initialized!\n");
		return;
	}

	if (!eink_is_on) {
		ESP_LOGE(__FUNCTION__, "E-ink display not on! Run eink_boot() first\n");
		return;
	}

	spi_transaction_t transaction{};
	TRY_OR_PRINT(spi_device_acquire_bus(eink_spi, portMAX_DELAY));

	if (mode != DisplayMode::Fast) {
		// Set border waveform to hold edges of display white
		gpio_set_level(DC_PIN, 0);
		transaction.length = 8;
		transaction.flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_CS_KEEP_ACTIVE;
		transaction.tx_data[0] = 0x3c;
		TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

		gpio_set_level(DC_PIN, 1);
		transaction.flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_CS_KEEP_ACTIVE;
		transaction.tx_data[0] = 0x60;
		TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

		// Set custom high and low voltages
		gpio_set_level(DC_PIN, 0);
		transaction.flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_CS_KEEP_ACTIVE;
		transaction.tx_data[0] = 0x04;
		TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

		gpio_set_level(DC_PIN, 1);
		transaction.length = 24;
		transaction.tx_data[0] = 0x41; // VSH1 to 15V
		transaction.tx_data[1] = 0x00; // VSH2 to 0V
		transaction.tx_data[2] = 0x32; // VSL to -15V
		TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

		// Set lut table
		gpio_set_level(DC_PIN, 0);
		transaction.length = 8;
		transaction.tx_data[0] = 0x32;
		TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

		gpio_set_level(DC_PIN, 1);
		transaction.flags = SPI_TRANS_CS_KEEP_ACTIVE;
		transaction.length = 153 * 8; // length of lut_partial
		transaction.tx_buffer = lut_partial;
		TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

		mode = DisplayMode::Fast;
	}

	// Send display update sequence option
	gpio_set_level(DC_PIN, 0);
	transaction.length = 8;
	transaction.flags = SPI_TRANS_CS_KEEP_ACTIVE | SPI_TRANS_USE_TXDATA;
	transaction.tx_data[0] = 0x22;
	TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

	gpio_set_level(DC_PIN, 1);
	transaction.tx_data[0] = 0xcf; // Display mode 2 etc.
	TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));

	// Trigger refresh
	gpio_set_level(DC_PIN, 0);
	transaction.flags = SPI_TRANS_USE_TXDATA;
	transaction.tx_data[0] = 0x20;
	TRY_OR_PRINT(spi_device_polling_transmit(eink_spi, &transaction));
	spi_device_release_bus(eink_spi);


	while(gpio_get_level(BUSY_PIN));
}

#ifdef __cplusplus
}
#endif
