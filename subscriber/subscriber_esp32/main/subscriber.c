#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "mqtt_client.h"
#include "nvs_flash.h"
#include "esp_netif.h"
#include "esp_wifi.h"

#include "eink.hpp"
#include "geometry.h"

#include <stdlib.h> // sprintf

extern unsigned char* font_bin;

static const char* TAG = "subscriber";

static unsigned char screen_buffer[128 * 296 / 8] = {};

struct device_status {
	float cpu_percent;
	float ram_percent;
	float temperature;
};

static esp_netif_t* g_sta_netif = NULL;

static volatile struct device_status g_status;
static volatile unsigned char g_status_populated = 0;
static volatile unsigned char g_connected = 0;

static float bigendian_to_float(char* x) {
	char buf[4] = {x[3], x[2], x[1], x[0]};
	return *(float*)(buf);
}

static void handle_wifi_event(void* arg, esp_event_base_t event_base,
							  int32_t event_id, void* event_data) {
	if	(event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
		esp_wifi_connect();
	} else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_CONNECTED) {
			ESP_ERROR_CHECK(esp_netif_create_ip6_linklocal(g_sta_netif));
	} else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
		ESP_LOGI(TAG, "Trying to reconnect to WiFi");
		esp_wifi_connect();
	} else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
		ip_event_got_ip_t* event = event_data;
		ESP_LOGI(TAG, "Got IP: " IPSTR, IP2STR(&event->ip_info.ip));
	} else if (event_base == IP_EVENT && event_id == IP_EVENT_GOT_IP6) {
		ip_event_got_ip6_t* event = event_data;
		esp_ip6_addr_t ip6 = event->ip6_info.ip;
		ESP_LOGI(TAG, "Got IPv6: " IPV6STR, IPV62STR(ip6));
		//if (ip6.addr[0] < 0xfc00)
		g_connected = 1;
	}
}

static void init_wifi() {
	ESP_ERROR_CHECK(nvs_flash_init());
	ESP_ERROR_CHECK(esp_netif_init());
	ESP_ERROR_CHECK(esp_event_loop_create_default());

	g_sta_netif = esp_netif_create_default_wifi_sta();

	wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
	ESP_ERROR_CHECK(esp_wifi_init(&cfg));

	esp_event_handler_instance_t instance_any_id;
	esp_event_handler_instance_t instance_got_ip;
	esp_event_handler_instance_t instance_got_ip6;

	ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT,
														ESP_EVENT_ANY_ID,
														&handle_wifi_event,
														NULL,
														&instance_any_id));
	ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT,
														IP_EVENT_STA_GOT_IP,
														&handle_wifi_event,
														NULL,
														&instance_got_ip));
	ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT,
														IP_EVENT_GOT_IP6,
														&handle_wifi_event,
														NULL,
														&instance_got_ip6));
	wifi_config_t wifi_config = {
		.sta = {
			.ssid = CONFIG_ESP_WIFI_SSID,
			.password = CONFIG_ESP_WIFI_PASSWORD
		}
	};

	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
	ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
	ESP_ERROR_CHECK(esp_wifi_start());

	while(!g_connected) vTaskDelay(100);
}

static void handle_data_event(void* event_data) {
	esp_mqtt_event_handle_t event = event_data;
	if (event->data_len < 1) {
		ESP_LOGI(TAG, "Empty event");
		return;
	}

	unsigned char event_type = event->data[0];
	char* payload = &(event->data[1]);
	if (event_type == 0x01) { // Status update
		g_status_populated = 1;
		g_connected = 1;
		g_status.cpu_percent = bigendian_to_float(&payload[0]);
		g_status.ram_percent = bigendian_to_float(&payload[4]);
		g_status.temperature = bigendian_to_float(&payload[8]);
		ESP_LOGI(TAG, "Got status update,\nCPU: %.2f%\nRAM: %.2f%\nTemp: %.2fC", g_status.cpu_percent, g_status.ram_percent, g_status.temperature);
	} else if (event_type == 0x02) { // LWT message
		g_connected = 0;
		ESP_LOGI(TAG, "Got Disconnect message");
	}
}

static void handle_mqtt_event(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data) {
	ESP_LOGI(TAG, "Handling event");
	esp_mqtt_event_handle_t event = event_data;
	esp_mqtt_client_handle_t client = event->client;
	switch (event_id) {
	case MQTT_EVENT_CONNECTED:
		ESP_LOGI(TAG, "Connected");
		int msg_id = esp_mqtt_client_subscribe(client, CONFIG_MQTT_TOPIC, 1);
		ESP_LOGI(TAG, "Subscribed to %s, msg: %d", CONFIG_MQTT_TOPIC, msg_id);
		break;
	case MQTT_EVENT_ERROR:
		ESP_LOGI(TAG, "Error");
		break;
	case MQTT_EVENT_DISCONNECTED:
		ESP_LOGI(TAG, "Disconnected");
		break;
	case MQTT_EVENT_DATA:
		ESP_LOGI(TAG, "Data event");
		handle_data_event(event_data);
		break;
	default:
		ESP_LOGI(TAG, "Unhandled MQTT event type");
	}
}

static void screen_update_loop() {
	eink_boot();

	for (unsigned int j = 0; j < 128 * 296 / 8; ++j) {
		screen_buffer[j] = 0xff;
	}

	unsigned int frames_since_full_update = 100;
	ESP_LOGI(TAG, "Starting loop...");

	while(!g_status_populated) vTaskDelay(100);

	const TickType_t frame_rate = pdMS_TO_TICKS(10000); // 10 seconds
	TickType_t last_wake_time = xTaskGetTickCount();

	unsigned char was_connected = 0;

	while(1) {
		//Update
		for (unsigned int j = 0; j < 128 * 296 / 8; ++j) {
			screen_buffer[j] = 0xff;
		}

		if (g_connected) {
			char label[32];
			sprintf(label, "CPU: %.0f%%", g_status.cpu_percent);
			draw_string(screen_buffer, 10, 10, label);
			draw_rect(screen_buffer, 10, 32, (int)(g_status.cpu_percent / 100.0f * 200.0f), 10, 0);

			sprintf(label, "RAM: %.0f%%", g_status.ram_percent);
			draw_string(screen_buffer, 10, 50, label);
			draw_rect(screen_buffer, 10, 72, (int)(g_status.ram_percent / 100.0f * 200.0f), 10, 0);

			sprintf(label, "TEMP: %.0f C", g_status.temperature);
			draw_string(screen_buffer, 10, 90, label);
			draw_rect(screen_buffer, 10, 112, (int)(g_status.temperature / 100.0f * 200.0f), 10, 0);
		} else {
			if (was_connected != 0) { // Just disconnected, should draw "disconnected"
				ESP_LOGI(TAG, "Drawing the disconnected frame");
				// Draw border
				draw_rect(screen_buffer, 10, 10, 276, 108, 0);
				draw_rect(screen_buffer, 20, 20, 256, 88, 1);

				const char* label = "DISCONNECTED";
				draw_string(screen_buffer, 50, 50, label);
				frames_since_full_update = 50; // force full update
			} else {
				vTaskDelayUntil(&last_wake_time, frame_rate);
				continue;
			}
		}
		was_connected = g_connected;

		//Draw
		if (frames_since_full_update >= 50) {
			eink_display(screen_buffer);
			frames_since_full_update = 0;
		} else {
			eink_write_image(screen_buffer);
			eink_display_fast();
			eink_write_old_image(screen_buffer);
			frames_since_full_update += 1;
		}

		vTaskDelayUntil(&last_wake_time, frame_rate);
	}
}

void app_main(void) {
	ESP_LOGI(TAG, "STARTING");
	eink_setup();
	init_wifi();

	esp_mqtt_client_config_t mqtt_config = {
		.broker.address.uri = CONFIG_MQTT_BROKER_URL
	};

	esp_mqtt_client_handle_t client = esp_mqtt_client_init(&mqtt_config);
	esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, handle_mqtt_event, NULL);

	esp_mqtt_client_start(client);

	ESP_LOGI(TAG, "Running screen update loop");
	screen_update_loop();
}
