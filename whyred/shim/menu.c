/*
 * Boot menu: Linux or iOS, drawn on the splash framebuffer. Volume up/down move, power picks.
 * With no key press Linux starts after MENU_TIMEOUT_S, as the phone did before the menu.
 *
 * Keys come from the PMICs over the SPMI arbiter v3 observer channels (the same reads as
 * bsd/dev/sweet_keys.c, patch 0964): power = PM660 PON RT_STS bit 0, volume down = bit 1,
 * volume up = PM660L GPIO7 RT_STS bit 0, low when pressed.
 *
 * Linux runs in place: build-dual.sh puts its Image at _head + 0x80000, which is where ABL loads
 * the stock kernel (0x80080000), and ABL placed the DTB and ramdisk after the whole image.
 */
#include <stdint.h>
#include "shim.h"
#include "font.h"

#ifndef MENU_TIMEOUT_S
#define MENU_TIMEOUT_S		5
#endif

#define SPMI_CORE		0x0800f000UL
#define SPMI_OBS		0x09400000UL
#define SPMI_APIDS		512u
#define PPID_PON		0x008u
#define PPID_GPIO7		0x2c6u
#define PON_RT_STS		0x10u	/* 0x0810 */
#define GPIO_RT_STS		0x10u	/* 0xc610 */

#define KEY_POWER		1u
#define KEY_DOWN		2u
#define KEY_UP			4u

extern char _head[];

/* Filled in by build-dual.sh after linking (found by its magic). Offsets are from _head. */
struct boot_table {
	char magic[8];
	uint64_t linux_off, linux_size;
	uint64_t xnu_off, xnu_size;
};
volatile struct boot_table boot_table = { { 'W', 'H', 'Y', 'B', 'O', 'O', 'T', '1' }, 0, 0, 0, 0 };

/* ---- keys ---- */

static uintptr_t ch_pon, ch_gpio;

static uintptr_t spmi_channel(uint32_t ppid)
{
	for (uint32_t i = 0; i < SPMI_APIDS; i++) {
		uint32_t map = rd32(SPMI_CORE + 0x800 + 4 * i);
		if (map != 0 && ((map >> 8) & 0xfff) == ppid)
			return SPMI_OBS + 0x8000UL * i;
	}
	return 0;
}

/* One byte from the peripheral the channel belongs to; -1 on error. */
static int spmi_read(uintptr_t ch, uint32_t reg)
{
	if (ch == 0)
		return -1;
	dsb();
	wr32(ch, (1u << 27) | ((reg & 0xff) << 4));	/* EXT_READL, one byte */
	dsb();
	for (int i = 0; i < 1000; i++) {
		uint32_t st = rd32(ch + 0x08);
		if (st & 1)
			return (st & 0x0e) ? -1 : (int)(rd32(ch + 0x18) & 0xff);
		delay_ms(1);
	}
	return -1;
}

static unsigned keys(void)
{
	unsigned k = 0;
	int pon = spmi_read(ch_pon, PON_RT_STS);
	int gpio = spmi_read(ch_gpio, GPIO_RT_STS);
	if (pon >= 0) {
		if (pon & 1)
			k |= KEY_POWER;
		if (pon & 2)
			k |= KEY_DOWN;
	}
	if (gpio >= 0 && !(gpio & 1))
		k |= KEY_UP;
	return k;
}

/* ---- drawing (xRGB8888 when fb_cpp is 4, grey levels otherwise) ---- */

#define BIG	6			/* 48 x 96 pixel glyphs */
#define SMALL	3

static void px(uint32_t x, uint32_t y, uint32_t rgb)
{
	if (x >= fb_w || y >= fb_h)
		return;
	uintptr_t a = fb_base + (uintptr_t)y * fb_stride + (uintptr_t)x * fb_cpp;
	if (fb_cpp == 4 && (a & 3) == 0) {
		wr32(a, rgb);
		return;
	}
	uint8_t g = (uint8_t)(((rgb >> 16 & 0xff) + (rgb >> 8 & 0xff) + (rgb & 0xff)) / 3);
	for (uint32_t i = 0; i < fb_cpp; i++)
		wr8(a + i, g);
}

static void rect(uint32_t x0, uint32_t y0, uint32_t w, uint32_t h, uint32_t rgb)
{
	for (uint32_t y = y0; y < y0 + h; y++)
		for (uint32_t x = x0; x < x0 + w; x++)
			px(x, y, rgb);
}

static uint32_t text_w(const char *s, uint32_t scale)
{
	uint32_t n = 0;
	while (s[n])
		n++;
	return n * 8 * scale;
}

static void text(uint32_t x, uint32_t y, const char *s, uint32_t scale, uint32_t fg, uint32_t bg)
{
	for (; *s; s++, x += 8 * scale) {
		char c = (*s >= 0x20 && *s < 0x7f) ? *s : '?';
		const unsigned char *g = font8x16[c - 0x20];
		for (uint32_t r = 0; r < 16; r++)
			for (uint32_t b = 0; b < 8; b++)
				rect(x + b * scale, y + r * scale, scale, scale, (g[r] & (0x80 >> b)) ? fg : bg);
	}
}

static void text_center(uint32_t y, const char *s, uint32_t scale, uint32_t fg, uint32_t bg)
{
	uint32_t w = text_w(s, scale);
	text(w < fb_w ? (fb_w - w) / 2 : 0, y, s, scale, fg, bg);
}

#define BG	0x00101418
#define FG	0x00e8e8e8
#define DIM	0x00808890
#define SEL	0x002f6fdf

static const char entries[2][6] = { "Linux", "iOS" };

static void draw_entry(int i, int selected)
{
	uint32_t h = 16 * BIG + 48, y = fb_h / 2 - h + (uint32_t)i * (h + 40);
	uint32_t bg = selected ? SEL : BG;
	rect(80, y, fb_w - 160, h, bg);
	text_center(y + 24, entries[i], BIG, FG, bg);
}

static void draw_footer(int seconds)
{
	uint32_t y = fb_h - 16 * SMALL * 4;
	char line[] = "Linux in 0 s";
	rect(0, y, fb_w, 16 * SMALL, BG);
	if (seconds >= 0) {
		line[9] = (char)('0' + (seconds > 9 ? 9 : seconds));
		text_center(y, line, SMALL, DIM, BG);
	}
}

static void draw_menu(int sel)
{
	rect(0, 0, fb_w, fb_h, BG);
	text_center(fb_h / 6, "Boot", BIG, FG, BG);
	text_center(fb_h / 6 + 16 * BIG + 24, "vol up/down: move   power: start", SMALL, DIM, BG);
	draw_entry(0, sel == 0);
	draw_entry(1, sel == 1);
}

/* 0 = Linux, 1 = iOS. iOS is offered only when the image carries a payload. */
int boot_menu(void)
{
	ch_pon = spmi_channel(PPID_PON);
	ch_gpio = spmi_channel(PPID_GPIO7);
	if (boot_table.xnu_size == 0)
		return 0;
	if (boot_table.linux_size == 0)
		return 1;

	int sel = 0;
	draw_menu(sel);
	uint64_t hz = rsr("cntfrq_el0");
	uint64_t deadline = now() + hz * MENU_TIMEOUT_S;
	int counting = (ch_pon != 0 || ch_gpio != 0), shown = -1;
	/* The power key that switched the phone on may still be down: wait for all keys up first. */
	unsigned prev = KEY_POWER | KEY_DOWN | KEY_UP;
	for (;;) {
		unsigned k = keys();
		unsigned pressed = k & ~prev;
		prev = k;
		if (pressed)
			counting = 0;
		if (pressed & (KEY_UP | KEY_DOWN)) {
			sel ^= 1;
			draw_entry(0, sel == 0);
			draw_entry(1, sel == 1);
		}
		if (pressed & KEY_POWER)
			return sel;
		if (counting) {
			uint64_t t = now();
			if (t >= deadline)
				return 0;
			int left = (int)((deadline - t + hz - 1) / hz);
			if (left != shown) {
				shown = left;
				draw_footer(left);
			}
		} else if (shown != -2) {
			shown = -2;
			draw_footer(-1);
		}
		delay_ms(20);
	}
}

/* Start the Linux Image in place with ABL's DTB. MMU and D-cache are still off. */
void __attribute__((noreturn)) linux_boot(uint64_t dtb)
{
	uintptr_t img = (uintptr_t)_head + boot_table.linux_off;
	rect(0, 0, fb_w, fb_h, 0);
	dsb();
	isb();
	__asm__ volatile("ic iallu\n\tdsb sy\n\tisb" ::: "memory");
	register uint64_t x0 __asm__("x0") = dtb;
	register uint64_t x1 __asm__("x1") = 0;
	register uint64_t x2 __asm__("x2") = 0;
	register uint64_t x3 __asm__("x3") = 0;
	register uint64_t x4 __asm__("x4") = img;
	__asm__ volatile("br x4" :: "r"(x0), "r"(x1), "r"(x2), "r"(x3), "r"(x4) : "memory");
	for (;;)
		;
}

/* Where build-dual.sh put the payload, or 0. */
int menu_payload(uintptr_t *start, uintptr_t *end)
{
	if (boot_table.xnu_size == 0)
		return 0;
	*start = (uintptr_t)_head + boot_table.xnu_off;
	*end = *start + boot_table.xnu_size;
	return 1;
}

/* The Image must sit at a 2 MB boundary + its text_offset, as ABL would have put it. */
const char *linux_check(void)
{
	if (boot_table.linux_size == 0)
		return "no Linux Image in this boot image";
	uintptr_t img = (uintptr_t)_head + boot_table.linux_off;
	if (rd32(img + 0x38) != 0x644d5241)		/* "ARM\x64" */
		return "Linux Image header missing";
	uint64_t text_offset = rd64(img + 8);
	if (((img - text_offset) & 0x1fffff) != 0)
		return "Linux Image not at 2 MB + text_offset";
	return 0;
}
