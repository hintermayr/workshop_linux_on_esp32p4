// SPDX-License-Identifier: GPL-2.0-only
/*
 * osk - minimaler On-Screen-Keyboard für die NoMMU-Linux-Konsole auf dem
 * JC1060P470C (7" 1024x600 JD9165 MIPI-DSI + GT911-Touch).
 *
 * Abhängigkeitsfrei: nur Kernel-UAPI (fb, input, uinput) + libc. Kein X11,
 * kein freetype/fontconfig. Cross-kompiliert nach riscv32-nommu-bFLT.
 *
 * Funktion:
 *   - zeichnet eine Tastatur in den unteren Teil von /dev/fb0 (RGB565 oder
 *     XRGB8888) mit eingebettetem 8x8-Bitmap-Font,
 *   - liest Touch-Events von einem evdev-Gerät (GT911 via goodix),
 *   - bildet Touch-Koordinaten auf Tasten ab,
 *   - injiziert die Taste über /dev/uinput als virtuelle Tastatur -> landet in
 *     der fbcon-Konsole (als wäre sie getippt).
 *
 * NOCH AM BOARD ZU TESTEN/KALIBRIEREN (braucht laufendes fbdev + GT911):
 *   - Touch-Achsen/Range (GT911 meldet i.d.R. Panel-Pixel 0..1023/0..599;
 *     sonst --cal skalieren),
 *   - fb-Pixelformat (16/32 bpp werden unterstützt),
 *   - evdev-Gerät (Auto-Suche nach ABS_X-fähigem Gerät, sonst --dev).
 *
 * Aufruf:  osk [--fb /dev/fb0] [--dev /dev/input/eventN] [--rows-frac 45] [--delay N]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/uinput.h>

/* --- eingebetteter 8x8-Font (dhepper/font8x8_basic, public domain), ASCII 0x20..0x7E --- */
static const unsigned char font8x8[95][8] = {
{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* space */
{0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00}, /* ! */
{0x36,0x36,0x00,0x00,0x00,0x00,0x00,0x00}, /* " */
{0x36,0x36,0x7F,0x36,0x7F,0x36,0x36,0x00}, /* # */
{0x0C,0x3E,0x03,0x1E,0x30,0x1F,0x0C,0x00}, /* $ */
{0x00,0x63,0x33,0x18,0x0C,0x66,0x63,0x00}, /* % */
{0x1C,0x36,0x1C,0x6E,0x3B,0x33,0x6E,0x00}, /* & */
{0x06,0x06,0x03,0x00,0x00,0x00,0x00,0x00}, /* ' */
{0x18,0x0C,0x06,0x06,0x06,0x0C,0x18,0x00}, /* ( */
{0x06,0x0C,0x18,0x18,0x18,0x0C,0x06,0x00}, /* ) */
{0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00}, /* * */
{0x00,0x0C,0x0C,0x3F,0x0C,0x0C,0x00,0x00}, /* + */
{0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x06}, /* , */
{0x00,0x00,0x00,0x3F,0x00,0x00,0x00,0x00}, /* - */
{0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x00}, /* . */
{0x60,0x30,0x18,0x0C,0x06,0x03,0x01,0x00}, /* / */
{0x3E,0x63,0x73,0x7B,0x6F,0x67,0x3E,0x00}, /* 0 */
{0x0C,0x0E,0x0C,0x0C,0x0C,0x0C,0x3F,0x00}, /* 1 */
{0x1E,0x33,0x30,0x1C,0x06,0x33,0x3F,0x00}, /* 2 */
{0x1E,0x33,0x30,0x1C,0x30,0x33,0x1E,0x00}, /* 3 */
{0x38,0x3C,0x36,0x33,0x7F,0x30,0x78,0x00}, /* 4 */
{0x3F,0x03,0x1F,0x30,0x30,0x33,0x1E,0x00}, /* 5 */
{0x1C,0x06,0x03,0x1F,0x33,0x33,0x1E,0x00}, /* 6 */
{0x3F,0x33,0x30,0x18,0x0C,0x0C,0x0C,0x00}, /* 7 */
{0x1E,0x33,0x33,0x1E,0x33,0x33,0x1E,0x00}, /* 8 */
{0x1E,0x33,0x33,0x3E,0x30,0x18,0x0E,0x00}, /* 9 */
{0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x00}, /* : */
{0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x06}, /* ; */
{0x18,0x0C,0x06,0x03,0x06,0x0C,0x18,0x00}, /* < */
{0x00,0x00,0x3F,0x00,0x00,0x3F,0x00,0x00}, /* = */
{0x06,0x0C,0x18,0x30,0x18,0x0C,0x06,0x00}, /* > */
{0x1E,0x33,0x30,0x18,0x0C,0x00,0x0C,0x00}, /* ? */
{0x3E,0x63,0x7B,0x7B,0x7B,0x03,0x1E,0x00}, /* @ */
{0x0C,0x1E,0x33,0x33,0x3F,0x33,0x33,0x00}, /* A */
{0x3F,0x66,0x66,0x3E,0x66,0x66,0x3F,0x00}, /* B */
{0x3C,0x66,0x03,0x03,0x03,0x66,0x3C,0x00}, /* C */
{0x1F,0x36,0x66,0x66,0x66,0x36,0x1F,0x00}, /* D */
{0x7F,0x46,0x16,0x1E,0x16,0x46,0x7F,0x00}, /* E */
{0x7F,0x46,0x16,0x1E,0x16,0x06,0x0F,0x00}, /* F */
{0x3C,0x66,0x03,0x03,0x73,0x66,0x7C,0x00}, /* G */
{0x33,0x33,0x33,0x3F,0x33,0x33,0x33,0x00}, /* H */
{0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, /* I */
{0x78,0x30,0x30,0x30,0x33,0x33,0x1E,0x00}, /* J */
{0x67,0x66,0x36,0x1E,0x36,0x66,0x67,0x00}, /* K */
{0x0F,0x06,0x06,0x06,0x46,0x66,0x7F,0x00}, /* L */
{0x63,0x77,0x7F,0x7F,0x6B,0x63,0x63,0x00}, /* M */
{0x63,0x67,0x6F,0x7B,0x73,0x63,0x63,0x00}, /* N */
{0x1C,0x36,0x63,0x63,0x63,0x36,0x1C,0x00}, /* O */
{0x3F,0x66,0x66,0x3E,0x06,0x06,0x0F,0x00}, /* P */
{0x1E,0x33,0x33,0x33,0x3B,0x1E,0x38,0x00}, /* Q */
{0x3F,0x66,0x66,0x3E,0x36,0x66,0x67,0x00}, /* R */
{0x1E,0x33,0x07,0x0E,0x38,0x33,0x1E,0x00}, /* S */
{0x3F,0x2D,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, /* T */
{0x33,0x33,0x33,0x33,0x33,0x33,0x3F,0x00}, /* U */
{0x33,0x33,0x33,0x33,0x33,0x1E,0x0C,0x00}, /* V */
{0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00}, /* W */
{0x63,0x63,0x36,0x1C,0x1C,0x36,0x63,0x00}, /* X */
{0x33,0x33,0x33,0x1E,0x0C,0x0C,0x1E,0x00}, /* Y */
{0x7F,0x63,0x31,0x18,0x4C,0x66,0x7F,0x00}, /* Z */
{0x1E,0x06,0x06,0x06,0x06,0x06,0x1E,0x00}, /* [ */
{0x03,0x06,0x0C,0x18,0x30,0x60,0x40,0x00}, /* backslash */
{0x1E,0x18,0x18,0x18,0x18,0x18,0x1E,0x00}, /* ] */
{0x08,0x1C,0x36,0x63,0x00,0x00,0x00,0x00}, /* ^ */
{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF}, /* _ */
{0x0C,0x0C,0x18,0x00,0x00,0x00,0x00,0x00}, /* ` */
{0x00,0x00,0x1E,0x30,0x3E,0x33,0x6E,0x00}, /* a */
{0x07,0x06,0x06,0x3E,0x66,0x66,0x3B,0x00}, /* b */
{0x00,0x00,0x1E,0x33,0x03,0x33,0x1E,0x00}, /* c */
{0x38,0x30,0x30,0x3e,0x33,0x33,0x6E,0x00}, /* d */
{0x00,0x00,0x1E,0x33,0x3f,0x03,0x1E,0x00}, /* e */
{0x1C,0x36,0x06,0x0f,0x06,0x06,0x0F,0x00}, /* f */
{0x00,0x00,0x6E,0x33,0x33,0x3E,0x30,0x1F}, /* g */
{0x07,0x06,0x36,0x6E,0x66,0x66,0x67,0x00}, /* h */
{0x0C,0x00,0x0E,0x0C,0x0C,0x0C,0x1E,0x00}, /* i */
{0x30,0x00,0x30,0x30,0x30,0x33,0x33,0x1E}, /* j */
{0x07,0x06,0x66,0x36,0x1E,0x36,0x67,0x00}, /* k */
{0x0E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, /* l */
{0x00,0x00,0x33,0x7F,0x7F,0x6B,0x63,0x00}, /* m */
{0x00,0x00,0x1F,0x33,0x33,0x33,0x33,0x00}, /* n */
{0x00,0x00,0x1E,0x33,0x33,0x33,0x1E,0x00}, /* o */
{0x00,0x00,0x3B,0x66,0x66,0x3E,0x06,0x0F}, /* p */
{0x00,0x00,0x6E,0x33,0x33,0x3E,0x30,0x78}, /* q */
{0x00,0x00,0x3B,0x6E,0x66,0x06,0x0F,0x00}, /* r */
{0x00,0x00,0x3E,0x03,0x1E,0x30,0x1F,0x00}, /* s */
{0x08,0x0C,0x3E,0x0C,0x0C,0x2C,0x18,0x00}, /* t */
{0x00,0x00,0x33,0x33,0x33,0x33,0x6E,0x00}, /* u */
{0x00,0x00,0x33,0x33,0x33,0x1E,0x0C,0x00}, /* v */
{0x00,0x00,0x63,0x6B,0x7F,0x7F,0x36,0x00}, /* w */
{0x00,0x00,0x63,0x36,0x1C,0x36,0x63,0x00}, /* x */
{0x00,0x00,0x33,0x33,0x33,0x3E,0x30,0x1F}, /* y */
{0x00,0x00,0x3F,0x19,0x0C,0x26,0x3F,0x00}, /* z */
{0x38,0x0C,0x0C,0x07,0x0C,0x0C,0x38,0x00}, /* { */
{0x18,0x18,0x18,0x00,0x18,0x18,0x18,0x00}, /* | */
{0x07,0x0C,0x0C,0x38,0x0C,0x0C,0x07,0x00}, /* } */
{0x6E,0x3B,0x00,0x00,0x00,0x00,0x00,0x00}, /* ~ */
};

/* --- Tastenmodell --- */
struct key {
	const char *label;	/* angezeigter Text (klein) */
	int keycode;		/* KEY_* an uinput */
	int shiftcode;		/* KEY_* bei Shift (0 = gleich) */
	int units;		/* Breite in Spalten-Einheiten (1 = normal) */
	int mod;		/* Modifier, der während des Drucks gehalten wird
				 * (0 = keiner; z. B. KEY_LEFTCTRL für Ctrl+C) */
};

/* 6 Reihen (5 Tastatur + Steuerleiste); Breite in Einheiten (10 Einheiten pro Reihe als Raster). */
static const struct key row0[] = {
	{"1",KEY_1,0,1},{"2",KEY_2,0,1},{"3",KEY_3,0,1},{"4",KEY_4,0,1},{"5",KEY_5,0,1},
	{"6",KEY_6,0,1},{"7",KEY_7,0,1},{"8",KEY_8,0,1},{"9",KEY_9,0,1},{"0",KEY_0,0,1},
};
static const struct key row1[] = {
	{"q",KEY_Q,0,1},{"w",KEY_W,0,1},{"e",KEY_E,0,1},{"r",KEY_R,0,1},{"t",KEY_T,0,1},
	{"y",KEY_Y,0,1},{"u",KEY_U,0,1},{"i",KEY_I,0,1},{"o",KEY_O,0,1},{"p",KEY_P,0,1},
};
static const struct key row2[] = {
	{"a",KEY_A,0,1},{"s",KEY_S,0,1},{"d",KEY_D,0,1},{"f",KEY_F,0,1},{"g",KEY_G,0,1},
	{"h",KEY_H,0,1},{"j",KEY_J,0,1},{"k",KEY_K,0,1},{"l",KEY_L,0,1},{"<-",KEY_BACKSPACE,0,1},
};
static const struct key row3[] = {
	{"z",KEY_Z,0,1},{"x",KEY_X,0,1},{"c",KEY_C,0,1},{"v",KEY_V,0,1},{"b",KEY_B,0,1},
	{"n",KEY_N,0,1},{"m",KEY_M,0,1},{"-",KEY_MINUS,0,1},{"/",KEY_SLASH,0,1},{"ent",KEY_ENTER,0,1},
};
static const struct key row4[] = {
	{"sh",KEY_LEFTSHIFT,0,2},{".",KEY_DOT,0,1},{"space",KEY_SPACE,0,5},{":",KEY_SEMICOLON,0,1},{"tab",KEY_TAB,0,1},
};
/* Steuerleiste (unterste Reihe): Tastenkombinationen für die Konsole.
 * Ctrl+C = SIGINT (bricht z. B. `top` ab), Ctrl+D = EOF/Logout, Ctrl+Z = SIGTSTP,
 * Esc, up/dn = Shell-History. 5. Wert = Modifier, der beim Druck gehalten wird. */
static const struct key row5[] = {
	{"Ctrl+C",KEY_C,0,3,KEY_LEFTCTRL},{"Ctrl+D",KEY_D,0,2,KEY_LEFTCTRL},
	{"Ctrl+Z",KEY_Z,0,2,KEY_LEFTCTRL},{"Esc",KEY_ESC,0,1},{"up",KEY_UP,0,1},{"dn",KEY_DOWN,0,1},
};

struct rowdef { const struct key *keys; int n; };
static const struct rowdef rows[] = {
	{row0, sizeof(row0)/sizeof(row0[0])},
	{row1, sizeof(row1)/sizeof(row1[0])},
	{row2, sizeof(row2)/sizeof(row2[0])},
	{row3, sizeof(row3)/sizeof(row3[0])},
	{row4, sizeof(row4)/sizeof(row4[0])},
	{row5, sizeof(row5)/sizeof(row5[0])},
};
#define NROWS (sizeof(rows)/sizeof(rows[0]))

/* --- Framebuffer --- */
static uint8_t *fbmem;
static struct fb_var_screeninfo vinfo;
static struct fb_fix_screeninfo finfo;
static int fb_bpp_bytes;
static int fbfd = -1;

/* Our DSI fbdev keeps the framebuffer in cached PSRAM and the GDMA scanout
 * reads it directly; CPU writes through the mmap bypass the driver's per-op
 * cache write-back, so after drawing we ask the driver to flush the FB.
 */
#define ESP32P4_FB_FLUSH	_IO('F', 0x21)
struct esp32p4_fb_flush_range { uint32_t offset, len; };
#define ESP32P4_FB_FLUSH_RANGE	_IOW('F', 0x22, struct esp32p4_fb_flush_range)
static void fb_flush(void)
{
	if (fbfd >= 0)
		ioctl(fbfd, ESP32P4_FB_FLUSH);
}
/* Nur die Zeilen [y, y+h) zurückschreiben statt des ganzen FB -- ein ganzer
 * FB-Flush pro Tastendruck hungert den Scanout aus (Flackern). */
static void fb_flush_rows(int y, int h)
{
	struct esp32p4_fb_flush_range r;
	if (fbfd < 0) return;
	if (y < 0) { h += y; y = 0; }
	if (y + h > (int)vinfo.yres) h = (int)vinfo.yres - y;
	if (h <= 0) return;
	r.offset = (uint32_t)y * finfo.line_length;
	r.len = (uint32_t)h * finfo.line_length;
	ioctl(fbfd, ESP32P4_FB_FLUSH_RANGE, &r);
}

static void put_pixel(int x, int y, uint32_t rgb)
{
	if (x < 0 || y < 0 || (uint32_t)x >= vinfo.xres || (uint32_t)y >= vinfo.yres)
		return;
	long off = (long)y * finfo.line_length + (long)x * fb_bpp_bytes;
	uint8_t r = (rgb >> 16) & 0xff, g = (rgb >> 8) & 0xff, b = rgb & 0xff;
	if (fb_bpp_bytes == 2) {
		uint16_t v = ((r & 0xf8) << 8) | ((g & 0xfc) << 3) | (b >> 3);
		*(uint16_t *)(fbmem + off) = v;
	} else { /* 4 bytes, XRGB8888 */
		*(uint32_t *)(fbmem + off) = (r << 16) | (g << 8) | b;
	}
}

static void fill_rect(int x, int y, int w, int h, uint32_t rgb)
{
	for (int yy = y; yy < y + h; yy++)
		for (int xx = x; xx < x + w; xx++)
			put_pixel(xx, yy, rgb);
}

static void draw_char(int x, int y, char c, int scale, uint32_t rgb)
{
	if (c < 0x20 || c > 0x7e)
		c = '?';
	const unsigned char *g = font8x8[c - 0x20];
	for (int row = 0; row < 8; row++)
		for (int col = 0; col < 8; col++)
			if (g[row] & (1 << col))
				fill_rect(x + col * scale, y + row * scale, scale, scale, rgb);
}

static void draw_text(int x, int y, const char *s, int scale, uint32_t rgb)
{
	for (; *s; s++, x += 8 * scale)
		draw_char(x, y, *s, scale, rgb);
}

/* --- Tasten-Layout-Geometrie (berechnet) --- */
struct keyrect { int x, y, w, h; const struct key *k; };
static struct keyrect krects[64];
static int nkrects;
static int kb_top;		/* y-Start der Tastatur */

#define COL_BG    0x202830
#define COL_KEY   0x3a4656
#define COL_KEYHI 0x6688cc
#define COL_TXT   0xf0f0f0

static void layout_and_draw(int hi_index)
{
	int W = vinfo.xres, H = vinfo.yres;
	int gap = 3;
	int rowh = (H - kb_top - gap) / NROWS;
	int unitw = (W - gap) / 10;	/* 10 Einheiten pro Reihe */
	nkrects = 0;
	fill_rect(0, kb_top, W, H - kb_top, COL_BG);
	for (int r = 0; r < (int)NROWS; r++) {
		int totunits = 0;
		for (int i = 0; i < rows[r].n; i++) totunits += rows[r].keys[i].units;
		int x = gap;
		int y = kb_top + gap + r * rowh;
		/* zentrieren, falls Reihe < 10 Einheiten */
		x += (W - gap - totunits * unitw) / 2;
		for (int i = 0; i < rows[r].n; i++) {
			const struct key *k = &rows[r].keys[i];
			int w = k->units * unitw - gap;
			int h = rowh - gap;
			uint32_t col = (nkrects == hi_index) ? COL_KEYHI : COL_KEY;
			fill_rect(x, y, w, h, col);
			int sc = 2;
			int tw = (int)strlen(k->label) * 8 * sc;
			draw_text(x + (w - tw) / 2, y + (h - 8 * sc) / 2, k->label, sc, COL_TXT);
			if (nkrects < (int)(sizeof(krects)/sizeof(krects[0]))) {
				krects[nkrects].x = x; krects[nkrects].y = y;
				krects[nkrects].w = w; krects[nkrects].h = h;
				krects[nkrects].k = k; nkrects++;
			}
			x += k->units * unitw;
		}
	}
	fb_flush();		/* push the drawing to PSRAM for the scanout DMA */
}

/* Nur EINE Taste neu zeichnen (Hervorhebung an/aus) — kein Vollbild-Repaint,
 * sonst flackert die ganze Tastatur bei jedem Tastendruck. */
static void draw_key(int i, int hi)
{
	if (i < 0 || i >= nkrects)
		return;
	struct keyrect *kr = &krects[i];
	int sc = 2;
	int tw = (int)strlen(kr->k->label) * 8 * sc;
	fill_rect(kr->x, kr->y, kr->w, kr->h, hi ? COL_KEYHI : COL_KEY);
	draw_text(kr->x + (kr->w - tw) / 2, kr->y + (kr->h - 8 * sc) / 2,
		  kr->k->label, sc, COL_TXT);
	fb_flush_rows(kr->y, kr->h);	/* nur diese Taste zurückschreiben, kein Vollbild-Flush */
}

static int hit_test(int px, int py)
{
	for (int i = 0; i < nkrects; i++)
		if (px >= krects[i].x && px < krects[i].x + krects[i].w &&
		    py >= krects[i].y && py < krects[i].y + krects[i].h)
			return i;
	return -1;
}

/* --- uinput virtuelle Tastatur --- */
static int uinput_fd = -1;

static int uinput_setup(void)
{
	int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
	if (fd < 0) { perror("open /dev/uinput"); return -1; }
	ioctl(fd, UI_SET_EVBIT, EV_KEY);
	ioctl(fd, UI_SET_EVBIT, EV_SYN);
	/* alle benutzten Keycodes + Modifier freischalten */
	for (int r = 0; r < (int)NROWS; r++)
		for (int i = 0; i < rows[r].n; i++) {
			ioctl(fd, UI_SET_KEYBIT, rows[r].keys[i].keycode);
			if (rows[r].keys[i].shiftcode)
				ioctl(fd, UI_SET_KEYBIT, rows[r].keys[i].shiftcode);
			if (rows[r].keys[i].mod)
				ioctl(fd, UI_SET_KEYBIT, rows[r].keys[i].mod);
		}
	ioctl(fd, UI_SET_KEYBIT, KEY_LEFTSHIFT);
	ioctl(fd, UI_SET_KEYBIT, KEY_LEFTCTRL);

	struct uinput_user_dev uidev;
	memset(&uidev, 0, sizeof(uidev));
	snprintf(uidev.name, sizeof(uidev.name), "osk-virtual-kbd");
	uidev.id.bustype = BUS_VIRTUAL;
	uidev.id.vendor = 0x1; uidev.id.product = 0x1; uidev.id.version = 1;
	if (write(fd, &uidev, sizeof(uidev)) < 0) { perror("write uidev"); close(fd); return -1; }
	if (ioctl(fd, UI_DEV_CREATE) < 0) { perror("UI_DEV_CREATE"); close(fd); return -1; }
	return fd;
}

static void emit(int fd, int type, int code, int val)
{
	struct input_event ev;
	memset(&ev, 0, sizeof(ev));
	ev.type = type; ev.code = code; ev.value = val;
	write(fd, &ev, sizeof(ev));
}

/* Taste tippen; optional mit gehaltenem Shift und/oder Modifier (z. B. KEY_LEFTCTRL).
 * Der Modifier geht als eigener Frame VOR der Taste raus, damit der VT-Keyboard-
 * Treiber den Ctrl-Zustand schon kennt, wenn 'c' ankommt -> ^C -> SIGINT. */
static void send_key(int keycode, int shift, int mod)
{
	if (mod) { emit(uinput_fd, EV_KEY, mod, 1); emit(uinput_fd, EV_SYN, SYN_REPORT, 0); }
	if (shift) emit(uinput_fd, EV_KEY, KEY_LEFTSHIFT, 1);
	emit(uinput_fd, EV_KEY, keycode, 1);
	emit(uinput_fd, EV_SYN, SYN_REPORT, 0);
	emit(uinput_fd, EV_KEY, keycode, 0);
	if (shift) emit(uinput_fd, EV_KEY, KEY_LEFTSHIFT, 0);
	emit(uinput_fd, EV_SYN, SYN_REPORT, 0);
	if (mod) { emit(uinput_fd, EV_KEY, mod, 0); emit(uinput_fd, EV_SYN, SYN_REPORT, 0); }
}

/* --- Touch-Gerät finden --- */
static int find_touch_dev(char *out, size_t outn)
{
	DIR *d = opendir("/dev/input");
	if (!d) return -1;
	struct dirent *de;
	char path[280];
	int found = -1;
	while ((de = readdir(d))) {
		if (strncmp(de->d_name, "event", 5)) continue;
		snprintf(path, sizeof(path), "/dev/input/%s", de->d_name);
		int fd = open(path, O_RDONLY);
		if (fd < 0) continue;
		unsigned long absbits = 0;
		if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(absbits)), &absbits) >= 0 &&
		    (absbits & (1 << ABS_X))) {
			snprintf(out, outn, "%s", path);
			found = 0; close(fd); break;
		}
		close(fd);
	}
	closedir(d);
	return found;
}

int main(int argc, char **argv)
{
	const char *fbpath = "/dev/fb0";
	char devpath[280] = "";
	int rows_frac = 45;	/* Prozent der Höhe für die Tastatur */
	int flip_x = 0, flip_y = 0, swap_xy = 0;	/* Touch-Achsen-Kalibrierung */

	int delay_s = 0;	/* --delay N: Startverzögerung IN osk (sleep = Syscall, kein Exec) */

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--fb") && i + 1 < argc) fbpath = argv[++i];
		else if (!strcmp(argv[i], "--dev") && i + 1 < argc) snprintf(devpath, sizeof(devpath), "%s", argv[++i]);
		else if (!strcmp(argv[i], "--rows-frac") && i + 1 < argc) rows_frac = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--delay") && i + 1 < argc) delay_s = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--flipx")) flip_x = 1;
		else if (!strcmp(argv[i], "--flipy")) flip_y = 1;
		else if (!strcmp(argv[i], "--swapxy")) swap_xy = 1;
	}

	/* NoMMU-Kniff: osk wird DIREKT von init (inittab) gestartet, damit keine
	 * Shell-/sleep-/nohup-Execs der ~471 KB BusyBox (order-7, 512-KB-Block!)
	 * im Boot-Allokationssturm nötig sind. Die Wartezeit, bis die Login-Prompt
	 * steht, liegt deshalb HIER als reiner Syscall; Geräte können beim frühen
	 * Start noch fehlen -> geduldig retryen statt sterben (kein Respawn-Sturm). */
	if (delay_s > 0) sleep(delay_s);

	for (int tries = 0; ; tries++) {
		fbfd = open(fbpath, O_RDWR);
		if (fbfd >= 0) break;
		if (tries >= 60) { perror("open fb"); return 1; }
		sleep(1);
	}
	if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo) < 0 ||
	    ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo) < 0) { perror("fb ioctl"); return 1; }
	fb_bpp_bytes = vinfo.bits_per_pixel / 8;
	if (fb_bpp_bytes != 2 && fb_bpp_bytes != 4) {
		fprintf(stderr, "osk: nur 16/32 bpp unterstützt (hier %u)\n", vinfo.bits_per_pixel);
		return 1;
	}
	long fbsize = (long)finfo.line_length * vinfo.yres;
	fbmem = mmap(NULL, fbsize, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
	if (fbmem == MAP_FAILED) { perror("mmap fb"); return 1; }

	printf("osk: fb %ux%u %ubpp line=%u\n", vinfo.xres, vinfo.yres,
	       vinfo.bits_per_pixel, finfo.line_length);

	uinput_fd = uinput_setup();
	if (uinput_fd < 0) return 1;

	if (!devpath[0]) {
		for (int tries = 0; find_touch_dev(devpath, sizeof(devpath)) < 0; tries++) {
			if (tries >= 60) {
				fprintf(stderr, "osk: kein Touch-Gerät (ABS_X) in /dev/input gefunden; --dev angeben\n");
				return 1;
			}
			sleep(1);
		}
	}
	int tfd = open(devpath, O_RDONLY);
	if (tfd < 0) { perror("open touch"); return 1; }
	printf("osk: touch=%s\n", devpath);
	{	/* Marker ins Kernel-Log: Start auch ohne stdout (inittab -> /dev/null) belegbar. */
		static const char kmsg[] = "P4OSK running: fb+uinput+touch ok\n";
		int kfd = open("/dev/kmsg", O_WRONLY);
		if (kfd >= 0) { write(kfd, kmsg, sizeof(kmsg) - 1); close(kfd); }
	}

	/* Touch-Range vom Gerät holen (für Skalierung auf fb-Pixel) */
	struct input_absinfo ax, ay;
	int have_range = 0;
	if (ioctl(tfd, EVIOCGABS(ABS_X), &ax) >= 0 && ioctl(tfd, EVIOCGABS(ABS_Y), &ay) >= 0 &&
	    ax.maximum > ax.minimum && ay.maximum > ay.minimum)
		have_range = 1;

	kb_top = vinfo.yres - (vinfo.yres * rows_frac / 100);

	/* Konsole (tty1) auf den Bereich ÜBER der Tastatur begrenzen -- in zwei Stufen:
	 * 1) TIOCSWINSZ verkleinert den VT WIRKLICH auf N Zeilen (Kernel: vc_do_resize).
	 *    Vollbild-Programme (top, vi, less) fragen die Groesse per TIOCGWINSZ ab und
	 *    koennen per absoluter Cursor-Adressierung gar nicht mehr unter die Tastatur
	 *    schreiben. Eine reine DECSTBM-Scroll-Region haelt nur das SCROLLEN auf --
	 *    `top` malte jede Sekunde ueber die Steuerleiste (Nutzer-Befund 2026-12-26).
	 * 2) DECSTBM + Cursor ans Ende der Region als Fallback, falls der ioctl scheitert.
	 * fbcon nutzt den 8x16-Font -> Zeile = 16 px, Spalte = 8 px (1024x600 -> 128x20
	 * bei rows_frac 45). Die Tastatur wird erst DANACH gezeichnet, damit ein
	 * Konsolen-Redraw durch das Resize sie nicht wegwischt. */
	{
		int rows = kb_top / 16;
		int cols = (int)vinfo.xres / 8;
		int t1 = open("/dev/tty1", O_WRONLY);
		if (t1 >= 0) {
			struct winsize ws;
			memset(&ws, 0, sizeof(ws));
			ws.ws_row = rows; ws.ws_col = cols;
			if (ioctl(t1, TIOCSWINSZ, &ws) < 0) perror("TIOCSWINSZ tty1");
			char seq[40];
			int sn = snprintf(seq, sizeof(seq),
					  "\033[1;%dr\033[%d;1H", rows, rows);
			if (write(t1, seq, sn) < 0) { /* egal */ }
			close(t1);
		}
	}

	layout_and_draw(-1);

	int cur_x = 0, cur_y = 0, touching = 0, cur_hit = -1;
	struct input_event ev;
	while (read(tfd, &ev, sizeof(ev)) == (int)sizeof(ev)) {
		if (ev.type == EV_ABS) {
			int v = ev.value;
			if (ev.code == ABS_X || ev.code == ABS_MT_POSITION_X) {
				if (have_range) v = (v - ax.minimum) * (int)vinfo.xres / (ax.maximum - ax.minimum);
				cur_x = v;	/* Rohwert (skaliert); Transform erst beim DOWN */
			} else if (ev.code == ABS_Y || ev.code == ABS_MT_POSITION_Y) {
				if (have_range) v = (v - ay.minimum) * (int)vinfo.yres / (ay.maximum - ay.minimum);
				cur_y = v;
			}
		} else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) {
			if (ev.value && !touching) {		/* touch down -> Taste senden */
				int px = cur_x, py = cur_y;
				if (swap_xy) { int t = px; px = py; py = t; }
				if (flip_x) px = (int)vinfo.xres - 1 - px;
				if (flip_y) py = (int)vinfo.yres - 1 - py;
				touching = 1;
				cur_hit = hit_test(px, py);
				if (cur_hit >= 0) {
					draw_key(cur_hit, 1);		/* nur diese Taste hervorheben */
					send_key(krects[cur_hit].k->keycode, 0, krects[cur_hit].k->mod);
				}
			} else if (!ev.value && touching) {	/* release -> Hervorhebung lösen */
				touching = 0;
				if (cur_hit >= 0) draw_key(cur_hit, 0);
				cur_hit = -1;
			}
		}
	}
	return 0;
}
