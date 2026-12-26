#pragma once
#include <stdbool.h>
#include "esp_err.h"

/* Bring up Ethernet (IP101/RMII) and start the DHCP client. */
esp_err_t net_start(void);

/* Block up to timeout_ms for a DHCP lease. Returns true if we got one. */
bool net_wait_ip(int timeout_ms);

/* Print current link/MAC/IP info (used by the `ip` shell command). */
void net_print_ip(void);
