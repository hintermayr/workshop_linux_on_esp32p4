/*
 * ESP32-P4 native-Linux boot-shim.
 *
 * Flow:  flash('kernel'/'dtb')  --copy-->  PSRAM region  --M-mode jump-->  Linux
 *
 * The ESP32-P4 can execute from the external PSRAM window (SOC_SPIRAM_XIP
 * _SUPPORTED=1), mapped at 0x4800_0000..0x4C00_0000. A NoMMU RISC-V kernel is
 * position-DEPENDENT: it must run at the physical base it was linked for
 * (CONFIG_PAGE_OFFSET). We therefore:
 *
 *   1. reserve one big, 2 MiB-aligned PSRAM region (so the base is a clean
 *      address the kernel can be relinked to),
 *   2. copy the kernel Image to its base and the DTB near its top,
 *   3. write back the data cache AND invalidate the instruction cache for the
 *      region (the CPU is about to *fetch* the bytes we just stored),
 *   4. hand off in M-mode with a0=hartid, a1=dtb (RISC-V boot protocol).
 *
 * Two-stage bring-up:
 *   - With EXPECTED_KADDR == 0 (scaffold) the shim only reserves + copies and
 *     PRINTS the region base, then stops. Relink the kernel's PAGE_OFFSET to
 *     that base and rebuild the DTB /memory node to match.
 *   - Set EXPECTED_KADDR to that base and SHIM_DO_JUMP=1 to actually boot. The
 *     shim refuses to jump if the freshly reserved base differs (heap drift),
 *     so it can never jump a kernel into the wrong address.
 */

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_partition.h"
#include "esp_heap_caps.h"
#include "esp_cache.h"
#include "soc/ext_mem_defs.h"	/* SOC_NON_CACHEABLE_OFFSET */
#include "hal/wdt_hal.h"
#include "soc/timer_group_struct.h"
#include "esp_cpu.h"
#include "kernel_jump.h"
#if SHIM_INIT_ETH
#include "freertos/task.h"
#include "esp_eth.h"
#include "esp_eth_mac_esp.h"
#include "esp_eth_phy.h"
#include "esp_event.h"
#endif
#if SHIM_INIT_SD
#include "driver/sdmmc_host.h"
#include "sdmmc_cmd.h"
#include "sd_protocol_types.h"		/* sdmmc_command_t, SCF_* (C6 SDIO probe) */
#include "sd_protocol_defs.h"		/* SD_IO_SEND_OP_COND, MMC_R4 */
#include "driver/gpio.h"
#include "esp_ldo_regulator.h"		/* P4 internal LDO VO4 -> microSD VDD rail (SD build) */
#endif
#if SHIM_INIT_USB
#include "esp_private/usb_phy.h"	/* usb_new_phy() host-mode PHY bring-up */
#include "soc/interrupts.h"		/* ETS_USB_OTG_INTR_SOURCE */
#endif

/*
 * Turn OFF every watchdog before handing control to Linux. Once we mask
 * interrupts and jump, nothing feeds them any more: the interrupt watchdog
 * (MWDT0) in particular fires within a few hundred ms and resets the chip
 * (seen as HP_SYS_HP_WDT_RESET) long before the kernel can reach earlycon.
 */
static void shim_disable_all_wdts(void)
{
	/* RTC / LP watchdog. */
	wdt_hal_context_t rwdt = RWDT_HAL_CONTEXT_DEFAULT();
	wdt_hal_write_protect_disable(&rwdt);
	wdt_hal_disable(&rwdt);
	wdt_hal_write_protect_enable(&rwdt);

	/* Timer-group watchdogs MWDT0 (also used as interrupt WDT) and MWDT1. */
	wdt_hal_context_t mwdt0 = { .inst = WDT_MWDT0, .mwdt_dev = &TIMERG0 };
	wdt_hal_write_protect_disable(&mwdt0);
	wdt_hal_disable(&mwdt0);
	wdt_hal_write_protect_enable(&mwdt0);

	wdt_hal_context_t mwdt1 = { .inst = WDT_MWDT1, .mwdt_dev = &TIMERG1 };
	wdt_hal_write_protect_disable(&mwdt1);
	wdt_hal_disable(&mwdt1);
	wdt_hal_write_protect_enable(&mwdt1);
}

static const char *TAG = "p4-shim";

#ifndef SHIM_DO_JUMP
#define SHIM_DO_JUMP 0
#endif

/* Base the kernel's CONFIG_PAGE_OFFSET was relinked to. 0 = scaffold/unknown. */
#ifndef EXPECTED_KADDR
#define EXPECTED_KADDR 0
#endif

/* Size of the "rootfs" flash window mmap'd for the Linux XIP romfs. */
#ifndef SHIM_XIP_MAP_SIZE
#define SHIM_XIP_MAP_SIZE 0x10000
#endif

/* One contiguous PSRAM region owned by Linux after the jump. */
#define KREGION_ALIGN   (2u * 1024 * 1024)      /* 2 MiB                        */
#define KREGION_SIZE    (26u * 1024 * 1024)     /* RAM we grant the kernel      */
#define KDTB_OFFSET     (KREGION_SIZE - 0x10000) /* DTB in the top 64 KiB       */

#if SHIM_INIT_ETH
/*
 * Bring the ESP32-P4 EMAC + IP101 PHY up here, BEFORE handing off to Linux,
 * using ESP-IDF's proven esp_eth path (same config as the FreeRTOS variant:
 * MDC=31 MDIO=52 REF_CLK=50 ext-in TX_EN=49 TXD=34/35 CRS_DV=28 RXD=29/30,
 * IP101 @ addr 1, reset GPIO 51). This enables the EMAC bus clock, the RMII
 * clocks and the MDIO CSR clock, routes the RMII pins through the GPIO matrix
 * and releases the PHY reset -- exactly the low-level state that the mainline
 * Linux stmmac/dwmac driver cannot set up on its own on this SoC. We leave it
 * running across the handoff; Linux re-does the DMA soft-reset + MAC config and
 * drives the PHY itself over MDIO, but inherits the clocked, pinned MAC.
 *
 * Everything here is best-effort and non-fatal: any failure just logs and
 * proceeds to the normal (working) Linux boot.
 */
#define SHIM_ETH_PHY_ADDR      1
#define SHIM_ETH_PHY_RST_GPIO  51
static volatile bool s_eth_link_up;

static void shim_eth_event(void *arg, esp_event_base_t base,
			   int32_t id, void *data)
{
	if (id == ETHERNET_EVENT_CONNECTED) {
		s_eth_link_up = true;
		ESP_LOGW(TAG, "ETH link UP (PHY auto-negotiated)");
	} else if (id == ETHERNET_EVENT_DISCONNECTED) {
		ESP_LOGW(TAG, "ETH link down");
	}
}

static void shim_bring_up_ethernet(void)
{
	esp_err_t err;

	err = esp_event_loop_create_default();
	if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
		ESP_LOGW(TAG, "eth: event loop create failed: %s",
			 esp_err_to_name(err));
		return;
	}

	/*
	 * Robustly hardware-reset the IP101G PHY before esp_eth touches it.
	 * Exactly the problem the SD code fixes on GPIO45: a WARM reset (the
	 * RTS/EN pulse from flashing or from a host opening the USB serial port)
	 * does NOT power-cycle the PHY, and leaves it wedged -- the RJ45 link LED
	 * may even light (PHY<->switch autoneg) while the PHY's MDIO/data path
	 * stays stuck, so Linux brings carrier up but the board transmits nothing
	 * and is unreachable. esp_eth's own reset_gpio pulse proved too short to
	 * clear that wedge. Assert RST_N (active low) for a solid 50 ms, release,
	 * then wait 50 ms for the PHY to come out of reset before esp_eth init.
	 * After this a warm reset recovers Ethernet without a cold power-cycle.
	 */
	/*
	 * RESTORED 2026-12-20: manual 50 ms GPIO51 PHY hardware-reset. Observed
	 * this session that warm resets (RTS/flash) leave the board emitting 0
	 * frames (carrier up, TX wedged) WITHOUT this, exactly the wedge the
	 * comment above describes; esp_eth's own reset_gpio pulse is too short to
	 * clear it. Assert RST_N low 50 ms, release, wait 50 ms, before esp_eth.
	 */
	{
		gpio_config_t phy_rst_io = {
			.pin_bit_mask = 1ULL << SHIM_ETH_PHY_RST_GPIO,
			.mode = GPIO_MODE_OUTPUT,
			.pull_up_en = GPIO_PULLUP_DISABLE,
			.pull_down_en = GPIO_PULLDOWN_DISABLE,
			.intr_type = GPIO_INTR_DISABLE,
		};
		gpio_config(&phy_rst_io);
		gpio_set_level(SHIM_ETH_PHY_RST_GPIO, 0);	/* assert reset (active low) */
		vTaskDelay(pdMS_TO_TICKS(50));
		gpio_set_level(SHIM_ETH_PHY_RST_GPIO, 1);	/* release */
		vTaskDelay(pdMS_TO_TICKS(50));
	}
	ESP_LOGW(TAG, "IP101G manual PHY reset (50ms GPIO%d) done before esp_eth init", SHIM_ETH_PHY_RST_GPIO);

	eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
	eth_esp32_emac_config_t esp32_cfg = ETH_ESP32_EMAC_DEFAULT_CONFIG();
	esp_eth_mac_t *mac = esp_eth_mac_new_esp32(&esp32_cfg, &mac_cfg);

	eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
	phy_cfg.phy_addr = SHIM_ETH_PHY_ADDR;
	phy_cfg.reset_gpio_num = SHIM_ETH_PHY_RST_GPIO;
	esp_eth_phy_t *phy = esp_eth_phy_new_ip101(&phy_cfg);

	if (!mac || !phy) {
		ESP_LOGW(TAG, "eth: mac/phy alloc failed");
		return;
	}

	esp_eth_config_t eth_cfg = ETH_DEFAULT_CONFIG(mac, phy);
	esp_eth_handle_t eth_handle = NULL;
	err = esp_eth_driver_install(&eth_cfg, &eth_handle);
	if (err != ESP_OK) {
		ESP_LOGW(TAG, "eth: driver_install failed: %s",
			 esp_err_to_name(err));
		return;
	}

	esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID,
				   shim_eth_event, NULL);

	err = esp_eth_start(eth_handle);
	if (err != ESP_OK) {
		ESP_LOGW(TAG, "eth: start failed: %s", esp_err_to_name(err));
		return;
	}

	ESP_LOGW(TAG, "EMAC clocked + RMII running; waiting up to 5 s for PHY link...");
	for (int i = 0; i < 50 && !s_eth_link_up; i++)
		vTaskDelay(pdMS_TO_TICKS(100));

	/*
	 * Quiesce the EMAC before the handoff. esp_eth left the DMA receiving and
	 * its interrupt asserted; if we hand that off, the EMAC interrupt fires the
	 * moment Linux routes the matrix source to a CLIC id but before stmmac has
	 * requested the IRQ -> fatal NULL deref in interrupt context. Disable the
	 * DMA interrupt-enable, clear pending status and stop MAC RX/TX by direct
	 * register writes. Clocks/RMII/PHY (in HP_SYS_CLKRST + the PHY chip) are
	 * left untouched, so Linux still inherits a clocked, link-ready MAC and
	 * owns the interrupt from a clean state. dwmac1000 regs: MAC config @ base,
	 * DMA status @ base+0x1014, DMA intr-enable @ base+0x101c.
	 */
	{
		volatile uint32_t *mac_cfg  = (volatile uint32_t *)0x50098000UL;
		volatile uint32_t *dma_stat = (volatile uint32_t *)0x50099014UL;
		volatile uint32_t *dma_ie   = (volatile uint32_t *)0x5009901cUL;
		*dma_ie = 0;			/* no DMA interrupts */
		*dma_stat = 0xffffffffU;	/* clear pending (W1C) */
		*mac_cfg &= ~((1U << 2) | (1U << 3));	/* clear MAC RX + TX enable */
	}
	ESP_LOGW(TAG, "EMAC quiesced (IRQ off, clocks kept) for Linux handoff (link_up=%d)",
		 (int)s_eth_link_up);
}
#endif /* SHIM_INIT_ETH */

#if SHIM_INIT_SD
/*
 * Bring up the SDMMC host (DesignWare MSHC @ 0x50083000) for Linux, same idea
 * as the EMAC: ESP-IDF's proven sdmmc_host path enables the peripheral clock
 * (from PLL_F160M), routes the 6 SD pins through the GPIO matrix and sets the
 * card clock; then we mask the controller's interrupts and hand off. We do NOT
 * probe the card (no sdmmc_card_init) - the SD protocol is Linux dw_mmc's job;
 * Linux resets + reprograms the controller. We also route interrupt-matrix
 * source 23 (ETS_SDIO_HOST_INTR_SOURCE) to CLIC id 24, which the DT names.
 * MILESTONE 1 (WiFi-via-C6): the microSD slot is hardware-dead, so we REPURPOSE
 * this single SDMMC host for the on-board ESP32-C6 WiFi co-processor, which hangs
 * off the SAME controller's slot (ESP-Hosted, SDIO 4-bit). We keep the slot that
 * Linux dw_mmc already scans (SLOT_1) but route its signals to the C6's pins and
 * release the C6 from reset (GPIO54) instead of the microSD power switch (GPIO45).
 * C6 SDIO pins (Zephyr board DTS, verified no conflict): CLK=18 CMD=19 D0..D3=14..17.
 * Original microSD pins were CLK=43 CMD=44 D0..D3=39..42, power-enable GPIO45.
 */
/*
 * BUILD TARGET for the single DW-MSHC: C6 WiFi co-processor (default) OR the
 * microSD card. They share the ONE SDMMC controller, and mainline dw_mmc is
 * single-slot, so exactly ONE target is active per firmware build. Select the
 * microSD build with -DSHIM_TARGET_SD=1 (idf.py ... -DSHIM_TARGET_SD=1, or add
 * it to the component CFLAGS). Default (unset) = C6, i.e. unchanged behaviour.
 * The matching Device Tree must be selected too: esp32p4-boot.dts for C6,
 * esp32p4-boot-sd.dts for microSD (see docs/2026-12-23-sd-card-bringup-plan.md).
 */
#ifndef SHIM_TARGET_SD
#define SHIM_TARGET_SD 0
#endif

#if SHIM_TARGET_SD
/* microSD socket SD1 (TF-07F), 4-bit, from the board schematic. */
#define SHIM_SD_CLK          43
#define SHIM_SD_CMD          44
#define SHIM_SD_D0           39
#define SHIM_SD_D1           40
#define SHIM_SD_D2           41
#define SHIM_SD_D3           42
#define SHIM_SD_PWR          45		/* microSD VDD high-side switch Q1 (AO3401, P-FET) */
#define SHIM_SD_PWR_ON_LEVEL 0		/* P-FET high-side: gate LOW enables VDD (verify at bring-up) */
#else
/* C6 ESP-Hosted SDIO co-processor (Zephyr board DTS, verified no conflict). */
#define SHIM_SD_CLK          18
#define SHIM_SD_CMD          19
#define SHIM_SD_D0           14
#define SHIM_SD_D1           15
#define SHIM_SD_D2           16
#define SHIM_SD_D3           17
#define SHIM_C6_RST          54		/* C6 reset/EN, active-high per board DTS */
#endif
/*
 * SLOT_0, not SLOT_1 (2026-12-23). Register snapshots proved the C6 answers the
 * ESP-IDF host but not Linux, with IDENTICAL HP_SYS_CLKRST clock/phase. The only
 * difference was the DW-MSHC per-slot regs: ESP-IDF SLOT_1 drove card1 (CLKENA
 * bit1, CLK_DIVIDER1, CLKSRC=4) and routed slot-1 CLK/CMD to the C6 pins;
 * mainline dw_mmc only ever drives slot/card 0 (CLKENA bit0, DIVIDER0, CLKSRC=0),
 * whose clock never reached the C6 -> RTO (CDONE still set, engine completes
 * internally). Using SLOT_0 here routes the slot-0 signals dw_mmc actually
 * drives to the C6 pins, so Linux and the C6 finally meet on the same slot.
 */
#define SHIM_SD_SLOT         SDMMC_HOST_SLOT_1
#define SHIM_SD_INTR_SOURCE  23
#define SHIM_SD_CLIC_ID      24
#define SHIM_SD_CARD_KHZ     20000	/* fixed handoff clock; Linux reprograms */

static void shim_bring_up_sd(void)
{
	/*
	 * ORDER MATTERS (2026-12-22). The PROVEN Arduino esp_hosted host brings the
	 * C6 up over SDIO on THIS board; a bare shim probe + Linux did not, with the
	 * SAME C6 firmware. The decisive difference is the init ORDER: esp_hosted
	 * runs _h_bus_init() (sdmmc_host_init + sdmmc_host_init_slot -> the SDIO pins
	 * are configured and DRIVEN to their idle levels) in transport_drv_init,
	 * and only LATER resets the C6 in transport_drv_reconfigure. So the C6
	 * samples its boot straps with the P4 already driving CLK/CMD/DAT. Our
	 * earlier shim reset the C6 FIRST (pins still high-Z, only the board's 51K
	 * pull-ups) -> the C6 booted with different strap levels and never came up
	 * as a responsive SDIO slave. Fix: set up the SDMMC host/slot (drive pins)
	 * FIRST, THEN reset the C6, THEN probe -- mirroring esp_hosted's order.
	 */
	esp_err_t err = sdmmc_host_init();
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "sdmmc_host_init failed: %s", esp_err_to_name(err));
		return;
	}
	sdmmc_slot_config_t slot = {
		.clk = SHIM_SD_CLK, .cmd = SHIM_SD_CMD,
		.d0 = SHIM_SD_D0, .d1 = SHIM_SD_D1,
		.d2 = SHIM_SD_D2, .d3 = SHIM_SD_D3,
		.d4 = -1, .d5 = -1, .d6 = -1, .d7 = -1,
		.cd = -1, .wp = -1,
		.width = 4,
		.flags = SDMMC_SLOT_FLAG_INTERNAL_PULLUP,
	};
	err = sdmmc_host_init_slot(SHIM_SD_SLOT, &slot);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "sdmmc_host_init_slot failed: %s", esp_err_to_name(err));
		return;
	}
	sdmmc_host_set_bus_width(SHIM_SD_SLOT, 4);
	sdmmc_host_set_card_clk(SHIM_SD_SLOT, SHIM_SD_CARD_KHZ);

	/*
	 * C6 reset -- EXACT replica of esp_hosted reset_slave(), run AFTER the SDMMC
	 * host/slot is up (see order note above). GROUND TRUTH from esp_hosted
	 * esp_hosted_config.h: RESET_ACTIVE_HIGH=y and the header's #ifdef (not #if)
	 * makes H_RESET_VAL_ACTIVE = H_GPIO_HIGH. GPIO54 is an ENABLE pin (active
	 * high). reset_slave(): HIGH(50) -> LOW(50) -> HIGH, ending driven HIGH =
	 * C6 ENABLED. (The prior LOW-ending sequence held the C6 disabled -> no
	 * SDIO response, both from the shim AND from Linux.) Linux glue must also
	 * end GPIO54 HIGH. Linux never touches GPIO54 after this (shim owns reset).
	 */
#if SHIM_TARGET_SD
	/*
	 * microSD VDD rail (schematic): SD1_VDD is supplied by the P4 INTERNAL LDO
	 * channel 4 (VO4, pin VFB_VO4) through R80(0R) + the Q1 high-side P-FET whose
	 * gate is GPIO45. So BOTH are needed: (1) enable VO4 at 3.3 V, (2) turn on the
	 * GPIO45 switch. Without VO4 the card gets no power even with GPIO45 on.
	 * (The C6 build runs off the main ESP_3V3 rail, so it needs neither.)
	 */
	{
		esp_ldo_channel_config_t ldo = { .chan_id = 4, .voltage_mv = 3300 };
		esp_ldo_channel_handle_t ldo_h = NULL;
		esp_err_t le = esp_ldo_acquire_channel(&ldo, &ldo_h);
		if (le != ESP_OK)
			ESP_LOGW(TAG, "esp_ldo_acquire_channel(VO4, 3300mV) failed: %s (microSD may get no VDD)",
				 esp_err_to_name(le));
		else
			ESP_LOGW(TAG, "microSD VDD: internal LDO VO4 enabled @3.3V");
	}
	/*
	 * microSD VDD switch: drive the Q1 high-side P-FET on via GPIO45 (LOW = ON;
	 * gate pulled to the rail by R7 -> OFF by default). No C6 reset in this build.
	 * Give the card a moment to power up before Linux dw_mmc takes the bus.
	 * POLARITY to confirm at bring-up: if no card is detected, flip SHIM_SD_PWR_ON_LEVEL.
	 */
	gpio_config_t io = {
		.pin_bit_mask = 1ULL << SHIM_SD_PWR,
		.mode = GPIO_MODE_OUTPUT,
		.pull_up_en = GPIO_PULLUP_DISABLE,
		.pull_down_en = GPIO_PULLDOWN_DISABLE,
	};
	gpio_config(&io);
	gpio_set_level(SHIM_SD_PWR, SHIM_SD_PWR_ON_LEVEL);	/* microSD VDD ON */
	vTaskDelay(pdMS_TO_TICKS(50));				/* VDD ramp / card power-up */
#else
	gpio_config_t io = {
		.pin_bit_mask = 1ULL << SHIM_C6_RST,
		.mode = GPIO_MODE_OUTPUT,
		.pull_up_en = GPIO_PULLUP_DISABLE,
		.pull_down_en = GPIO_PULLDOWN_DISABLE,
	};
	gpio_config(&io);
	/* NOTE (2026-12-24): a hardened LOW-first 500 ms reset was tried to recover
	 * a crashed C6 on a WARM reboot - it did NOT help (GPIO54/EN cannot revive a
	 * crashed C6; only a physical power-cycle does). Reverted to the original
	 * sequence that is known to give a clean C6 (association) on a COLD boot. */
	gpio_set_level(SHIM_C6_RST, 1);		/* ACTIVE = enable (esp_hosted H_RESET_VAL_ACTIVE=HIGH) */
	vTaskDelay(pdMS_TO_TICKS(50));
	gpio_set_level(SHIM_C6_RST, 0);		/* INACTIVE = disable (reset pulse) */
	vTaskDelay(pdMS_TO_TICKS(50));
	gpio_set_level(SHIM_C6_RST, 1);		/* ACTIVE -> C6 ENABLED, stays driven HIGH */
	vTaskDelay(pdMS_TO_TICKS(1300));	/* C6 cold-boot (esp_hosted waits ~1s here) */
#endif

	/*
	 * DIAGNOSTIC (2026-12-22): probe the C6 as an SDIO device from the PROVEN
	 * ESP-IDF host (SDIO-only: CMD0 reset, then CMD5 IO_SEND_OP_COND). A valid
	 * R4 means the C6 answers over these exact pins/clock in the known-good
	 * stack -> any Linux non-response is a Linux dw_mmc-side fault. Silence here
	 * means a board/pin/C6-state fault reproducible in ESP-IDF itself.
	 *
	 * 2026-12-23: probe GATED OFF. It proved the C6 answers at 400 kHz, but the
	 * ESP SDIO slave is enumerated exactly ONCE by esp_hosted; a shim probe that
	 * partially enumerates (CMD5 inquiry) may leave the slave in a state Linux
	 * cannot re-enumerate after its controller reset. Leave the C6 untouched so
	 * Linux performs the single clean enumeration.
	 */
	if (0) {	/* 2026-12-23: shim enumeration DISABLED -- let Linux be the SOLE enumerator.
			 * (A shim sdmmc_card_init here pre-enumerates the slave; Linux then
			 *  re-enumerates and the slave's SLC/TOKEN reads back 0. Test if a
			 *  single Linux-only enumeration leaves TOKEN loaded.)
			 * 2026-12-23 ABEND: probe RE-ENABLED (slot1 test) -- test whether the shim's CMD0/CMD5
			 * inquiry leaves the ESP-hosted SDIO slave in a state Linux cannot
			 * re-enumerate. C6 is still reset above; Linux is the sole enumerator. */
		/* SDIO enumeration must start slow: CMD5 at <=400 kHz. Probing at the
		 * 20 MHz handoff clock is a false negative (C6 cannot answer that fast
		 * before high-speed is negotiated). Drop to 400 kHz for the probe. */
		/* DECISIVE: run the FULL standard ESP-IDF SDIO enumeration, exactly like
		 * esp_hosted's hosted_sdio_card_init() does (SDMMC_HOST_DEFAULT on slot 1,
		 * 4-bit, aligned-buf on P4). sdmmc_card_init does CMD0/CMD5-OCR-loop/CMD3/
		 * CMD7/CCCR with CRC-checked responses -> success means the C6 truly
		 * enumerates with the full ESP-IDF stack on this exact slot/pin config. */
		sdmmc_host_t hcfg = SDMMC_HOST_DEFAULT();
		hcfg.slot = SHIM_SD_SLOT;
		hcfg.flags = SDMMC_HOST_FLAG_4BIT | SDMMC_HOST_FLAG_ALLOC_ALIGNED_BUF;
		hcfg.max_freq_khz = 20000;	/* apples-to-apples with Linux: run the CMD53
						 * reads at 20 MHz, the exact speed Linux uses.
						 * Enumeration still starts at 400 kHz internally. */
		static sdmmc_card_t s_card;
		esp_err_t ce = sdmmc_card_init(&hcfg, &s_card);
		if (ce == ESP_OK) {
			ESP_LOGW(TAG, "C6 sdmmc_card_init OK: RCA=0x%04x is_sdio=%d num_io_func=%d real_freq=%dkHz => C6 REALLY enumerates on slot%d/card%d",
				 (unsigned)s_card.rca, (int)s_card.is_sdio,
				 (int)s_card.num_io_functions, (int)s_card.real_freq_khz,
				 (int)SHIM_SD_SLOT, (int)SHIM_SD_SLOT);
			/* DECISIVE C6-vs-Linux split: read the esp_hosted SLCHOST regs on
			 * func 1 (same mask 0x3FF ESP-IDF uses). Non-zero TOKEN/version =>
			 * the network_adapter slave app is RUNNING (so any all-zero read in
			 * Linux is a host-side CMD53 issue). All-zero here => the C6 app is
			 * NOT up (download/ROM mode or FW not running), i.e. a C6-side issue. */
			uint8_t fn_en = 0;
			sdmmc_io_read_byte(&s_card, 0, 0x02 /*CCCR FN_ENABLE*/, &fn_en);
			sdmmc_io_write_byte(&s_card, 0, 0x02, fn_en | 0x02, NULL); /* enable func1 */
			vTaskDelay(pdMS_TO_TICKS(20));
			uint32_t tok = 0, iraw = 0, sc0 = 0, intst = 0;
			esp_err_t et = sdmmc_io_read_bytes(&s_card, 1, 0x044, &tok, 4);   /* TOKEN_RDATA */
			esp_err_t ei = sdmmc_io_read_bytes(&s_card, 1, 0x050, &iraw, 4);  /* INT_RAW */
			esp_err_t es = sdmmc_io_read_bytes(&s_card, 1, 0x06c, &sc0, 4);   /* SCRATCH_0 */
			esp_err_t en = sdmmc_io_read_bytes(&s_card, 1, 0x058, &intst, 4); /* INT_ST */
			ESP_LOGW(TAG, "C6 SLCHOST@ESP-IDF fn_en=0x%02x TOKEN=0x%08x INT_RAW=0x%08x INT_ST=0x%08x SCRATCH0=0x%08x (e=%d%d%d%d)",
				 (unsigned)(fn_en | 0x02), (unsigned)tok, (unsigned)iraw,
				 (unsigned)intst, (unsigned)sc0, (int)et, (int)ei, (int)en, (int)es);
		} else {
			volatile uint32_t *RR = (volatile uint32_t *)0x50083000UL;
			ESP_LOGE(TAG, "C6 sdmmc_card_init FAILED: %s (RINTSTS=0x%08x) => even full ESP-IDF enum does NOT see the C6 now",
				 esp_err_to_name(ce), (unsigned)RR[0x44 / 4]);
		}
		/* KNOWN-GOOD register snapshot (C6 answered at this exact clock/phase).
		 * Compare against what the Linux glue programs. CLKDIV is the DW-MSHC
		 * card divider; CLKRST01/02 are the HP_SYS_CLKRST host div + phase. */
		{
			volatile uint32_t *R = (volatile uint32_t *)0x50083000UL;
			ESP_LOGW(TAG, "GOOD-REGS A: CTRL=0x%08x PWREN=0x%08x TMOUT=0x%08x CTYPE=0x%08x INTMASK=0x%08x",
				 (unsigned)R[0x00/4], (unsigned)R[0x04/4], (unsigned)R[0x14/4],
				 (unsigned)R[0x18/4], (unsigned)R[0x24/4]);
			ESP_LOGW(TAG, "GOOD-REGS B: CMD=0x%08x FIFOTH=0x%08x CDTHR=0x%08x UHS=0x%08x CLKENA=0x%08x CLKDIV=0x%08x CLKSRC=0x%08x",
				 (unsigned)R[0x2c/4], (unsigned)R[0x4c/4], (unsigned)R[0x100/4],
				 (unsigned)R[0x74/4], (unsigned)R[0x10/4], (unsigned)R[0x08/4], (unsigned)R[0x0c/4]);
			ESP_LOGW(TAG, "GOOD-REGS C (P4-spez): CLK_EDGE_SEL=0x%08x RAW_INTS=0x%08x DLL_CLK_CONF=0x%08x",
				 (unsigned)R[0x800/4], (unsigned)R[0x804/4], (unsigned)R[0x808/4]);
			/* GOOD-REGS D: GPIO-matrix + IO_MUX routing the SDIO pins to the C6.
			 * GPIO base 0x500e0000: OUT_SEL[n]=+0x558+4n, IN_SEL[sig]=+0x158+4sig,
			 * ENABLE=+0x20. IO_MUX base 0x500e1000: pad[n]=+0x4+4n. */
			{
				volatile uint32_t *G = (volatile uint32_t *)0x500e0000UL;
				volatile uint32_t *M = (volatile uint32_t *)0x500e1000UL;
				ESP_LOGW(TAG, "GOOD-REGS D OUT_SEL: CLK18=0x%08x CMD19=0x%08x D0_14=0x%08x D1_15=0x%08x D2_16=0x%08x D3_17=0x%08x",
					 (unsigned)G[(0x558+4*18)/4], (unsigned)G[(0x558+4*19)/4],
					 (unsigned)G[(0x558+4*14)/4], (unsigned)G[(0x558+4*15)/4],
					 (unsigned)G[(0x558+4*16)/4], (unsigned)G[(0x558+4*17)/4]);
				ESP_LOGW(TAG, "GOOD-REGS D IN_SEL: sig0=0x%08x sig1_CMD=0x%08x sig2_D0=0x%08x sig3=0x%08x sig4=0x%08x sig5=0x%08x ENABLE=0x%08x",
					 (unsigned)G[(0x158+4*0)/4], (unsigned)G[(0x158+4*1)/4],
					 (unsigned)G[(0x158+4*2)/4], (unsigned)G[(0x158+4*3)/4],
					 (unsigned)G[(0x158+4*4)/4], (unsigned)G[(0x158+4*5)/4],
					 (unsigned)G[0x20/4]);
				ESP_LOGW(TAG, "GOOD-REGS D IO_MUX: CLK18=0x%08x CMD19=0x%08x D0_14=0x%08x D1_15=0x%08x D2_16=0x%08x D3_17=0x%08x",
					 (unsigned)M[(0x4+4*18)/4], (unsigned)M[(0x4+4*19)/4],
					 (unsigned)M[(0x4+4*14)/4], (unsigned)M[(0x4+4*15)/4],
					 (unsigned)M[(0x4+4*16)/4], (unsigned)M[(0x4+4*17)/4]);
			}
		}
	}

	/*
	 * NO SD-memory card probe here (2026-12-22): the C6 is an SDIO-only device.
	 * ESP-IDF's sdmmc_card_init() runs CMD0/CMD8/ACMD41 (SD *memory* init) which
	 * the C6's ESP-Hosted SDIO slave does not implement; a failed SD probe can
	 * leave the slave's command state machine confused so Linux's later CMD0/CMD5
	 * does not cleanly enumerate it. We only mux the pins + enable the C6 above
	 * and hand a pristine bus to Linux, which does the real SDIO (CMD5) init.
	 */

	/* Mask/clear the DW-MSHC interrupts so none fires between the matrix
	 * route below and dw_mmc requesting the IRQ. CTRL@0x00 (bit4 INT_ENABLE),
	 * INTMASK@0x24, RINTSTS@0x44 (W1C). */
	{
		volatile uint32_t *sd_ctrl    = (volatile uint32_t *)(0x50083000UL + 0x00);
		volatile uint32_t *sd_intmask = (volatile uint32_t *)(0x50083000UL + 0x24);
		volatile uint32_t *sd_rintsts = (volatile uint32_t *)(0x50083000UL + 0x44);
		*sd_intmask = 0;
		*sd_rintsts = 0xffffffffU;
		*sd_ctrl &= ~(1U << 4);
	}

	/* Route interrupt-matrix source 23 -> CLIC id 24 (same mechanism as EMAC). */
	*(volatile uint32_t *)(0x500d6000UL + 4UL * SHIM_SD_INTR_SOURCE) = SHIM_SD_CLIC_ID;

#if SHIM_TARGET_SD
	ESP_LOGW(TAG, "SDMMC host up for microSD (slot %d pins CLK%d/CMD%d/D%d-%d, 4-bit, %d kHz, VDD GPIO%d), IRQ src %d -> CLIC %d; handed to Linux",
		 (int)SHIM_SD_SLOT, SHIM_SD_CLK, SHIM_SD_CMD, SHIM_SD_D0, SHIM_SD_D3,
		 SHIM_SD_CARD_KHZ, SHIM_SD_PWR, SHIM_SD_INTR_SOURCE, SHIM_SD_CLIC_ID);
#else
	ESP_LOGW(TAG, "SDMMC host up for C6-SDIO (slot %d pins CLK%d/CMD%d/D%d-%d, 4-bit, %d kHz), IRQ src %d -> CLIC %d; handed to Linux",
		 (int)SHIM_SD_SLOT, SHIM_SD_CLK, SHIM_SD_CMD, SHIM_SD_D0, SHIM_SD_D3,
		 SHIM_SD_CARD_KHZ, SHIM_SD_INTR_SOURCE, SHIM_SD_CLIC_ID);
#endif
}
#endif /* SHIM_INIT_SD */

#if SHIM_INIT_USB
/*
 * Bring up the USB 2.0 High-Speed OTG controller (Synopsys DWC_HS @ 0x50000000)
 * for Linux, same philosophy as the EMAC/SDMMC: do only what Linux's generic
 * dwc2 driver cannot do on this SoC, then hand off. Linux has no P4 clock or
 * PHY driver, so the shim must (1) enable the controller bus clock and the
 * internal UTMI PHY and put the OTG core in HOST mode -- usb_new_phy() does all
 * three -- and (2) route interrupt-matrix source ETS_USB_OTG_INTR_SOURCE to a
 * free CLIC id that the DT names. The Waveshare DevKit wires its 4 USB-A ports
 * through an on-board CH334 hub with board-supplied VBUS, so no OTG/VBUS GPIO
 * handling is needed here. Linux dwc2 then does the core soft-reset, host-mode
 * config and root-hub/enumeration itself.
 */
#define SHIM_USB_BASE        0x50000000UL
#define SHIM_USB_INTR_SOURCE ETS_USB_OTG_INTR_SOURCE
#define SHIM_USB_CLIC_ID     25		/* free CLIC id (20 systimer,21 usj,22 emac,24 sd,26 uart0) */

static void shim_bring_up_usb(void)
{
	usb_phy_handle_t phy = NULL;
	usb_phy_config_t phy_conf = {
		.controller = USB_PHY_CTRL_OTG,
		.target     = USB_PHY_TARGET_UTMI,	/* internal high-speed UTMI PHY */
		.otg_mode   = USB_OTG_MODE_HOST,
		.otg_speed  = USB_PHY_SPEED_HIGH,
	};
	esp_err_t err = usb_new_phy(&phy_conf, &phy);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "usb_new_phy(host) failed: %s", esp_err_to_name(err));
		return;
	}

	/*
	 * Quiesce the DWC core so nothing fires between the matrix route below and
	 * Linux dwc2 requesting the IRQ (it soft-resets the core anyway). GAHBCFG
	 * @0x008 bit0 = GlblIntrEn, GINTMSK @0x018, GINTSTS @0x014 (W1C).
	 */
	{
		volatile uint32_t *gahbcfg = (volatile uint32_t *)(SHIM_USB_BASE + 0x008);
		volatile uint32_t *gintsts = (volatile uint32_t *)(SHIM_USB_BASE + 0x014);
		volatile uint32_t *gintmsk = (volatile uint32_t *)(SHIM_USB_BASE + 0x018);
		*gahbcfg &= ~1U;
		*gintmsk = 0;
		*gintsts = 0xffffffffU;
	}

	/* Route interrupt-matrix source -> CLIC id (same mechanism as EMAC/SDMMC). */
	*(volatile uint32_t *)(0x500d6000UL + 4UL * SHIM_USB_INTR_SOURCE) = SHIM_USB_CLIC_ID;

	ESP_LOGW(TAG, "USB-OTG HS up (host, UTMI/HS), IRQ src %d -> CLIC %d; handed to Linux",
		 (int)SHIM_USB_INTR_SOURCE, SHIM_USB_CLIC_ID);
}
#endif /* SHIM_INIT_USB */

void app_main(void)
{
	ESP_LOGI(TAG, "ESP32-P4 Linux boot-shim starting");

#if SHIM_INIT_ETH
	shim_bring_up_ethernet();
#endif
#if SHIM_INIT_SD
	shim_bring_up_sd();
#endif
#if SHIM_INIT_USB
	shim_bring_up_usb();
#endif

	const esp_partition_t *kp = esp_partition_find_first(
		ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, "kernel");
	const esp_partition_t *dp = esp_partition_find_first(
		ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, "dtb");
	if (!kp || !dp) {
		ESP_LOGE(TAG, "kernel/dtb partition missing — flash payload first");
		return;
	}

#if SHIM_XIP_PROBE
	/*
	 * XIP: memory-map the "rootfs" partition into the CPU flash window and KEEP
	 * the handle (do NOT munmap) so the cache-MMU mapping persists across the
	 * jump. Linux mounts a romfs XIP from this window via an mtd-rom/physmap DT
	 * node whose reg address we runtime-patch (below) to the window vaddr.
	 */
	uint32_t xip_rootfs_vaddr = 0;
	{
		const esp_partition_t *rp = esp_partition_find_first(
			ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, "rootfs");
		if (!rp) {
			ESP_LOGE(TAG, "XIP: rootfs partition missing");
		} else {
			const void *xp = NULL;
			esp_partition_mmap_handle_t xh = 0;
			esp_err_t xe = esp_partition_mmap(rp, 0, SHIM_XIP_MAP_SIZE,
							  ESP_PARTITION_MMAP_DATA, &xp, &xh);
			if (xe == ESP_OK && xp) {
				xip_rootfs_vaddr = (uint32_t)(uintptr_t)xp;
				uint32_t w0 = *(const volatile uint32_t *)xp;
				ESP_LOGW(TAG,
				 "XIP: rootfs (%u KiB) mmap'd at vaddr=0x%08x word[0]=0x%08x",
				 (unsigned)(SHIM_XIP_MAP_SIZE >> 10),
				 (unsigned)xip_rootfs_vaddr, (unsigned)w0);
			} else {
				ESP_LOGE(TAG, "XIP: esp_partition_mmap failed: %s",
					 esp_err_to_name(xe));
			}
		}
	}
#endif

	/* One aligned region; base is what the kernel is/was relinked to. */
	uint8_t *region = heap_caps_aligned_alloc(KREGION_ALIGN, KREGION_SIZE,
						  MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
	if (!region) {
		ESP_LOGE(TAG, "cannot reserve %u MiB of aligned PSRAM",
			 KREGION_SIZE >> 20);
		return;
	}

	uint8_t *kdst = region;
	uint8_t *ddst = region + KDTB_OFFSET;

	/* Copy kernel Image and DTB from flash into the PSRAM region. */
	esp_err_t err = esp_partition_read(kp, 0, kdst, kp->size);
	if (err == ESP_OK)
		err = esp_partition_read(dp, 0, ddst, dp->size);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "payload read failed: %s", esp_err_to_name(err));
		return;
	}

	/*
	 * Linux DMA pools in internal SRAM. The peripheral DMA masters (EMAC,
	 * SD/MMC) are not coherent with the CPU caches, and PSRAM is both cached
	 * and not reliably reachable by the EMAC DMA, so Linux keeps its DMA
	 * memory in DMA-capable internal SRAM:
	 *   - a small shared-dma-pool for coherent descriptor rings, and
	 *   - a larger restricted-dma-pool that streaming packet buffers are
	 *     bounced through.
	 * Internal L2MEM is itself cached, so the CPU reaches both via the
	 * non-cacheable alias (base + SOC_NON_CACHEABLE_OFFSET); the DMA masters
	 * only accept the REAL SRAM base. We therefore hand Linux the REAL base
	 * in the DTB (the kernel maps the CPU side at the alias) and write back +
	 * invalidate the cached lines first so none can later evict over the SRAM
	 * the CPU now drives uncached. Each pool has a recognisable placeholder
	 * <base size> cell pair in the DTB that we overwrite in place; must happen
	 * BEFORE the cache write-back of the region below.
	 */
	{
		struct { uint32_t placeholder, size; const char *name; } pools[] = {
			{ 0x5fff0000U, 0x00040000U, "coherent" },	/* 256 KiB: rings + 128 KiB TX bounce */
		};
		for (unsigned p = 0; p < sizeof(pools)/sizeof(pools[0]); p++) {
			void *mem = heap_caps_aligned_alloc(4096, pools[p].size,
				MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
			if (!mem) {
				ESP_LOGE(TAG, "cannot reserve %u KiB internal DMA %s pool",
					 (unsigned)(pools[p].size >> 10), pools[p].name);
				return;
			}
			uint32_t base = (uint32_t)(uintptr_t)mem;
			esp_cache_msync(mem, pools[p].size,
					ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_TYPE_DATA |
					ESP_CACHE_MSYNC_FLAG_INVALIDATE);
			bool patched = false;
			for (size_t i = 0; i + 8 <= dp->size; i += 4) {
				uint32_t a = ((uint32_t)ddst[i] << 24) | ((uint32_t)ddst[i+1] << 16) |
					     ((uint32_t)ddst[i+2] << 8) | ddst[i+3];
				uint32_t b = ((uint32_t)ddst[i+4] << 24) | ((uint32_t)ddst[i+5] << 16) |
					     ((uint32_t)ddst[i+6] << 8) | ddst[i+7];
				if (a == pools[p].placeholder && b == pools[p].size) {
					ddst[i+0] = (base >> 24) & 0xff;
					ddst[i+1] = (base >> 16) & 0xff;
					ddst[i+2] = (base >> 8) & 0xff;
					ddst[i+3] = base & 0xff;
					patched = true;
					break;
				}
			}
			if (!patched) {
				ESP_LOGE(TAG, "DTB %s-pool placeholder 0x%08x/size 0x%x not found",
					 pools[p].name, (unsigned)pools[p].placeholder,
					 (unsigned)pools[p].size);
				return;
			}
			ESP_LOGW(TAG, "Linux DMA %s pool: %u KiB internal SRAM @ 0x%08x (CPU alias +0x%08x)",
				 pools[p].name, (unsigned)(pools[p].size >> 10), (unsigned)base,
				 (unsigned)SOC_NON_CACHEABLE_OFFSET);
		}
	}

#if SHIM_XIP_PROBE
	/*
	 * Patch the romfs mtd-rom/physmap node's placeholder reg address with the
	 * runtime CPU flash-window vaddr the "rootfs" partition got mmap'd to, so
	 * Linux's physmap driver points mtd0 at the live flash window. Same in-place
	 * big-endian <addr size> search as the DMA pools above. Must precede the
	 * cache writeback below.
	 */
	if (xip_rootfs_vaddr) {
		const uint32_t ph = 0x4f1f0000U, sz = (uint32_t)SHIM_XIP_MAP_SIZE;
		bool patched = false;
		for (size_t i = 0; i + 8 <= dp->size; i += 4) {
			uint32_t a = ((uint32_t)ddst[i] << 24) | ((uint32_t)ddst[i+1] << 16) |
				     ((uint32_t)ddst[i+2] << 8) | ddst[i+3];
			uint32_t b = ((uint32_t)ddst[i+4] << 24) | ((uint32_t)ddst[i+5] << 16) |
				     ((uint32_t)ddst[i+6] << 8) | ddst[i+7];
			if (a == ph && b == sz) {
				ddst[i+0] = (xip_rootfs_vaddr >> 24) & 0xff;
				ddst[i+1] = (xip_rootfs_vaddr >> 16) & 0xff;
				ddst[i+2] = (xip_rootfs_vaddr >> 8) & 0xff;
				ddst[i+3] = xip_rootfs_vaddr & 0xff;
				patched = true;
				break;
			}
		}
		ESP_LOGW(TAG, "XIP: romfs physmap placeholder 0x%08x/0x%x -> vaddr 0x%08x (patched=%d)",
			 (unsigned)ph, (unsigned)sz, (unsigned)xip_rootfs_vaddr, (int)patched);
	}
#endif

	/*
	 * Coherence: we wrote the kernel/DTB through the data path, but the core
	 * is about to FETCH the kernel as instructions. Write the data cache back
	 * to PSRAM, then invalidate the instruction cache for the region so the
	 * fetch sees the bytes we stored (Zifencei is not guaranteed on this core,
	 * so we use the IDF cache maintenance API rather than fence.i).
	 */
	/*
	 * Cache coherence for the handoff. Two distinct hazards on this core:
	 *
	 *  (1) Writeback: push any kernel/DTB bytes we stored through the data
	 *      cache out to physical PSRAM.
	 *  (2) Invalidate: esp_partition_read may DMA straight to PSRAM, and the
	 *      soft jump never flushes the L2/data cache — so a stale line left
	 *      from a PREVIOUS kernel load would shadow the fresh PSRAM data and
	 *      the kernel would read an old (wrong) value (observed: the earlycon
	 *      table's setup pointer read back as a stale address and the indirect
	 *      call faulted). Dropping the data-cache lines makes the kernel miss
	 *      to PSRAM and read the freshly loaded image.
	 *
	 * Instruction cache is left alone: it is cold for this region after reset,
	 * and an explicit TYPE_INST op over the whole region was found to leave the
	 * CPU unable to fetch _start.
	 */
	esp_cache_msync(region, KREGION_SIZE,
			ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_TYPE_DATA);
	esp_cache_msync(region, KREGION_SIZE,
			ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_TYPE_DATA);

	ESP_LOGI(TAG, "PSRAM region base = %p  (size %u MiB, align 2 MiB)",
		 region, KREGION_SIZE >> 20);
	ESP_LOGI(TAG, "  kernel @ %p (%u B)   dtb @ %p (%u B)",
		 kdst, (unsigned)kp->size, ddst, (unsigned)dp->size);
	ESP_LOGI(TAG, "Relink kernel CONFIG_PAGE_OFFSET to 0x%08x and set the DTB "
		      "/memory base to the same.", (unsigned)(uintptr_t)region);

#if SHIM_DO_JUMP
	if (EXPECTED_KADDR == 0) {
		ESP_LOGW(TAG, "SHIM_DO_JUMP set but EXPECTED_KADDR==0 — refusing "
			      "to jump until the relink address is pinned.");
		return;
	}
	if ((uintptr_t)region != (uintptr_t)EXPECTED_KADDR) {
		ESP_LOGE(TAG, "region base %p != EXPECTED_KADDR 0x%08x (heap drift) "
			      "— NOT jumping.", region, (unsigned)EXPECTED_KADDR);
		return;
	}
	/*
	 * The P4 is dual-core. We only hand Core0 to Linux (UP kernel); Core1 is
	 * still running ESP-IDF/FreeRTOS and shares hardware such as SYSTIMER
	 * (esp_timer). Once Linux reconfigures that, Core1 faults and its handler
	 * triggers a chip-wide reset. Freeze the other core before the handoff.
	 */
	{
		int me = esp_cpu_get_core_id();
		esp_cpu_stall(me ^ 1);
		ESP_LOGW(TAG, "stalled core %d; Core%d goes to Linux", me ^ 1, me);
	}

	/*
	 * Quiesce the Espressif interrupt matrix for Core0 before the handoff.
	 * Linux has no irqchip for the matrix yet; if any peripheral source is
	 * still routed to a CPU interrupt line and asserting when Linux executes
	 * local_irq_enable() (sets mstatus.MIE), the pending interrupt fires with
	 * nothing to dispatch/mask it and the chip resets. Route every source to
	 * line 0 (disabled) and clear the core's mie so nothing is pending.
	 * Matrix: INTERRUPT_CORE0 base 0x500D6000, 128 MAP regs at +0x000..+0x1FC.
	 */
	/*
	 * PMP: grant U-mode RWX to the PSRAM window so Linux userspace can run.
	 *
	 * IDF's esp_cpu_configure_region_protection() programs and LOCKS PMP
	 * entries 0-8 and 11-15, enforcing W^X; the external-RAM window has no
	 * matching entry, so M-mode reaches it by default-allow (that is how the
	 * kernel executes from PSRAM) but U-mode is default-denied — BusyBox init
	 * then faults on its first instruction fetch (instruction access fault).
	 * There is no mseccfg/RLB on this core (csrr mseccfg traps illegal), so the
	 * locked entries cannot be rewritten. But entries 9 and 10 are left UNLOCKED
	 * and OFF (pmpcfg2 reads 0x80000089: byte9=byte10=0x00). We claim entry 9:
	 * a naturally-aligned 64 MiB NAPOT over the whole PSRAM window
	 * 0x48000000-0x4C000000 with R|W|X and the lock bit CLEAR, so the rule
	 * survives into Linux and applies to U-mode. No higher-priority (0-8) entry
	 * matches this window, so entry 9 governs it. head.S's attempt to set the
	 * locked entry 0 is ignored but harmless, and the kernel never touches
	 * entry 9, so the grant persists for the whole run.
	 *
	 * NAPOT(base=0x48000000, size=0x04000000) -> pmpaddr = (base|(size/2-1))>>2
	 *   = (0x48000000 | 0x01FFFFFF) >> 2 = 0x49FFFFFF >> 2 = 0x127FFFFF
	 * pmpcfg byte for entry 9 = PMP_A_NAPOT(0x18) | R|W|X(0x07) = 0x1F, L=0.
	 */
	{
		unsigned long cfg2 = 0;
		__asm__ volatile("li t0, 0x127FFFFF; csrw 0x3b9, t0" ::: "t0", "memory"); /* pmpaddr9 */
		__asm__ volatile("li t0, 0x00001F00; csrs 0x3a2, t0" ::: "t0", "memory"); /* set entry9 cfg = NAPOT|RWX */
		__asm__ volatile("csrr %0, 0x3a2" : "=r"(cfg2));
		ESP_LOGW(TAG, "PMP entry9 set for U-mode RWX on PSRAM; pmpcfg2=0x%08lx", cfg2);
	}

	/*
	 * PMP entry 10: grant U-mode R+X on the whole 0x40000000-0x44000000 flash
	 * cache window, so U-mode can XIP flat binaries straight out of the romfs
	 * we mapped there (text fetched in place; data/bss/GOT still copied to RAM).
	 * Without this, binfmt_flat maps the text at 0x4003xxxx but the first U-mode
	 * instruction fetch takes an instruction-access-fault (cause 1): M-mode
	 * reaches flash by default-allow, but U-mode is default-denied and no IDF
	 * entry 0-8 matches this window. Entry 10 is left UNLOCKED+OFF by IDF; no
	 * higher-priority entry matches the window, so entry 10 governs it for
	 * U-mode and survives into Linux (the kernel never touches it). Read-only
	 * flash, so R|X only (no W).
	 *   NAPOT(base=0x40000000, size=0x04000000)
	 *     -> pmpaddr10 = (0x40000000 | 0x01FFFFFF) >> 2 = 0x107FFFFF
	 *   pmpcfg byte(entry10) = NAPOT(0x18) | R|X(0x05) = 0x1D, L=0
	 *   entry 10 lives in pmpcfg2 byte 2 (bits 16-23) -> 0x001D0000
	 */
	{
		unsigned long cfg2 = 0;
		__asm__ volatile("li t0, 0x107FFFFF; csrw 0x3ba, t0" ::: "t0", "memory"); /* pmpaddr10 */
		__asm__ volatile("li t0, 0x001D0000; csrs 0x3a2, t0" ::: "t0", "memory"); /* entry10 cfg = NAPOT|R|X */
		__asm__ volatile("csrr %0, 0x3a2" : "=r"(cfg2));
		ESP_LOGW(TAG, "PMP entry10 set for U-mode R+X on flash window; pmpcfg2=0x%08lx", cfg2);
	}

	{
		volatile uint32_t *imap = (volatile uint32_t *)0x500D6000u;
		for (int i = 0; i < 128; i++)
			imap[i] = 0;
		__asm__ volatile("csrw mie, zero" ::: "memory");
	}

	ESP_LOGW(TAG, "disabling watchdogs and handing off to Linux "
		      "(a0=0, a1=%p)...", ddst);
	shim_disable_all_wdts();
	/*
	 * NOTE (2026-12-20): two usj_raw_puts() test lines used to sit here. The
	 * USB-Serial-JTAG port is not wired on the Waveshare DevKit, so every
	 * character ran into its 2,000,000-spin DATA_FREE timeout: ~23 s of dead
	 * time between this log line and the kernel's first marker. Removed.
	 */
	shim_jump_to_kernel(kdst, 0, ddst);
#else
	ESP_LOGW(TAG, "SHIM_DO_JUMP=0: scaffold mode, no handoff. Note the base "
		      "above, relink the kernel, then rebuild with -DSHIM_DO_JUMP=1 "
		      "-DEXPECTED_KADDR=<base>.");
	/* Re-print on a loop so a capture that starts after USB re-enumeration
	 * still sees the reserved base (the one-shot prints above race with it). */
	for (;;) {
		vTaskDelay(pdMS_TO_TICKS(1500));
		ESP_LOGI(TAG, "[scaffold] PSRAM region base = 0x%08x  "
			      "(relink CONFIG_PAGE_OFFSET here)",
			 (unsigned)(uintptr_t)region);
	}
#endif
}
