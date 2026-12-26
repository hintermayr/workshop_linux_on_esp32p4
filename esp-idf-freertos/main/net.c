/*
 * Ethernet (IP101 PHY, RMII) + DHCP for the Waveshare ESP32-P4 Module DevKit.
 * The ESP-IDF default P4 EMAC pinout already matches this board
 * (MDC=31, MDIO=52, REF_CLK=50 ext-in, TX_EN=49, TXD=34/35, CRS_DV=28,
 *  RXD=29/30); we only add the PHY reset (GPIO51) and PHY address (1).
 */

#include <string.h>
#include "net.h"
#include "esp_log.h"
#include "esp_eth.h"
#include "esp_eth_mac_esp.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#define ETH_PHY_ADDR       1
#define ETH_PHY_RST_GPIO   51

static const char *TAG = "net";
static esp_netif_t *s_eth_netif;
static EventGroupHandle_t s_net_events;
#define GOT_IP_BIT BIT0

static void eth_event_handler(void *arg, esp_event_base_t base,
			      int32_t id, void *data)
{
	if (id == ETHERNET_EVENT_CONNECTED)
		ESP_LOGI(TAG, "link up");
	else if (id == ETHERNET_EVENT_DISCONNECTED)
		ESP_LOGW(TAG, "link down");
}

static void got_ip_handler(void *arg, esp_event_base_t base,
			   int32_t id, void *data)
{
	ip_event_got_ip_t *e = (ip_event_got_ip_t *)data;
	ESP_LOGI(TAG, "DHCP lease: " IPSTR " / gw " IPSTR,
		 IP2STR(&e->ip_info.ip), IP2STR(&e->ip_info.gw));
	xEventGroupSetBits(s_net_events, GOT_IP_BIT);
}

esp_err_t net_start(void)
{
	s_net_events = xEventGroupCreate();

	ESP_ERROR_CHECK(esp_netif_init());
	ESP_ERROR_CHECK(esp_event_loop_create_default());

	esp_netif_config_t netif_cfg = ESP_NETIF_DEFAULT_ETH();
	s_eth_netif = esp_netif_new(&netif_cfg);

	eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
	eth_esp32_emac_config_t esp32_cfg = ETH_ESP32_EMAC_DEFAULT_CONFIG();
	esp_eth_mac_t *mac = esp_eth_mac_new_esp32(&esp32_cfg, &mac_cfg);

	eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
	phy_cfg.phy_addr = ETH_PHY_ADDR;
	phy_cfg.reset_gpio_num = ETH_PHY_RST_GPIO;
	esp_eth_phy_t *phy = esp_eth_phy_new_ip101(&phy_cfg);

	esp_eth_config_t eth_cfg = ETH_DEFAULT_CONFIG(mac, phy);
	esp_eth_handle_t eth_handle = NULL;
	ESP_ERROR_CHECK(esp_eth_driver_install(&eth_cfg, &eth_handle));

	ESP_ERROR_CHECK(esp_netif_attach(s_eth_netif,
					 esp_eth_new_netif_glue(eth_handle)));

	ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID,
						   eth_event_handler, NULL));
	ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP,
						   got_ip_handler, NULL));

	ESP_LOGI(TAG, "starting Ethernet, waiting for DHCP...");
	ESP_ERROR_CHECK(esp_eth_start(eth_handle));
	return ESP_OK;
}

bool net_wait_ip(int timeout_ms)
{
	if (!s_net_events)
		return false;
	EventBits_t b = xEventGroupWaitBits(s_net_events, GOT_IP_BIT, pdFALSE,
					    pdTRUE, pdMS_TO_TICKS(timeout_ms));
	return (b & GOT_IP_BIT) != 0;
}

void net_print_ip(void)
{
	if (!s_eth_netif) {
		printf("ethernet not started\n");
		return;
	}
	esp_netif_ip_info_t ip;
	if (esp_netif_get_ip_info(s_eth_netif, &ip) != ESP_OK) {
		printf("no ip info\n");
		return;
	}
	uint8_t mac[6] = {0};
	esp_netif_get_mac(s_eth_netif, mac);
	printf("link : %s\n", esp_netif_is_netif_up(s_eth_netif) ? "up" : "down");
	printf("MAC  : %02x:%02x:%02x:%02x:%02x:%02x\n",
	       mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
	printf("IP   : " IPSTR "\n", IP2STR(&ip.ip));
	printf("mask : " IPSTR "\n", IP2STR(&ip.netmask));
	printf("gw   : " IPSTR "\n", IP2STR(&ip.gw));
}
