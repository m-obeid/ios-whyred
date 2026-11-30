/*
 * Boot menu: Linux or iOS, drawn on the splash framebuffer. Volume up/down move, power picks.
 * With no key press Linux starts after MENU_TIMEOUT_S, as the phone did before the menu.
 *
 * Keys come from the PMICs over the SPMI arbiter v3 observer channels (the same reads as
 * bsd/dev/sweet_keys.c, patch 0964): power = PM660 PON RT_STS bit 0, volume down = bit 1,
 * volume up = PM660L GPIO7 RT_STS bit 0, low when pressed.
 *
 * Linux runs in place: mkdual.py puts its Image at _head + 0x80000, which is where ABL loads the
 * stock kernel (0x80080000). The kernel blob holds only the shim and Linux, so it ends where the stock
 * kernel ends (ABL refused a 61 MB blob with the payload inside: it stayed in fastboot).
 * The ramdisk is Linux's initrd, then (4K aligned) the XNU payload as LZ4 legacy frames. For Linux the
 * shim cuts /chosen linux,initrd-end back to the initrd. For XNU it unpacks the payload to XNU_UNPACK,
 * RAM outside XNU's memory (Linux System RAM 0x94b00000-0x9cbfffff, unused before a kernel runs).
 */
#include <stdint.h>
#include "shim.h"
#include "font.h"

#ifndef MENU_TIMEOUT_S
#define MENU_TIMEOUT_S		10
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

#define XNU_UNPACK		0x94b00000UL
#define XNU_UNPACK_MAX		0x08000000UL

/* Filled in by mkdual.py after linking (found by its magic). linux_off is from _head, the rest from
 * the ramdisk start. */
struct boot_table {
	char magic[8];
	uint64_t linux_off, linux_size;
	uint64_t initrd_size;
	uint64_t xnu_off, xnu_lz4_size, xnu_size;
};
volatile struct boot_table boot_table = { { 'W', 'H', 'Y', 'B', 'O', 'O', 'T', '2' }, 0, 0, 0, 0, 0, 0 };

/* ---- /chosen in the DTB ABL gave us ---- */

static volatile uint8_t *chosen_prop(uintptr_t dtb, const char *name, uint32_t *len)
{
	const volatile uint8_t *b = (const volatile uint8_t *)dtb;
	if (be32(b) != 0xd00dfeed)
		return 0;
	const volatile uint8_t *p = b + be32(b + 8);
	const volatile uint8_t *strs = b + be32(b + 12);
	const volatile uint8_t *end = b + be32(b + 4);
	int depth = 0, in_chosen = 0;
	while (p < end) {
		uint32_t tok = be32(p);
		p += 4;
		if (tok == 1) {
			depth++;
			if (depth == 2 && streq(p, "chosen"))
				in_chosen = 1;
			while (*p)
				p++;
			p = align4(p + 1);
		} else if (tok == 2) {
			if (depth == 2)
				in_chosen = 0;
			depth--;
		} else if (tok == 3) {
			uint32_t l = be32(p);
			if (in_chosen && depth == 2 && streq(strs + be32(p + 4), name)) {
				*len = l;
				return (volatile uint8_t *)(p + 8);
			}
			p = align4(p + 8 + l);
		} else if (tok != 4) {
			break;
		}
	}
	return 0;
}

static int chosen_get(uintptr_t dtb, const char *name, uint64_t *v)
{
	uint32_t len;
	volatile uint8_t *d = chosen_prop(dtb, name, &len);
	if (d == 0 || (len != 4 && len != 8))
		return 0;
	*v = len == 4 ? be32(d) : (uint64_t)be32(d) << 32 | be32(d + 4);
	return 1;
}

static int chosen_set(uintptr_t dtb, const char *name, uint64_t v)
{
	uint32_t len;
	volatile uint8_t *d = chosen_prop(dtb, name, &len);
	if (d == 0 || (len != 4 && len != 8))
		return 0;
	for (uint32_t i = 0; i < len; i++)
		d[i] = (uint8_t)(v >> (8 * (len - 1 - i)));
	return 1;
}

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

/*
 * Where Linux must run: the 2 MB boundary below the shim + text_offset, which is where ABL puts the stock
 * kernel (0x80080000). ABL does not load the shim there with the Image 0x80000 above it ("not at 2 MB
 * + text_offset"), so the Image moves down. The shim may be in the way, so a trampoline placed behind
 * the Image does the copy and the jump.
 */
extern char linux_tramp[], linux_tramp_end[];

static uintptr_t linux_dest(void)
{
	uintptr_t img = (uintptr_t)_head + boot_table.linux_off;
	return ((uintptr_t)_head & ~0x1fffffUL) + rd64(img + 8);
}

/* Start the Linux Image with ABL's DTB. MMU and D-cache are still off. */
void __attribute__((noreturn)) linux_boot(uint64_t dtb)
{
	uintptr_t img = (uintptr_t)_head + boot_table.linux_off;
	uintptr_t dst = linux_dest();
	uintptr_t tramp = (img + boot_table.linux_size + 0xfff) & ~0xfffUL;
	uint64_t rd;
	if (boot_table.xnu_size != 0 && chosen_get(dtb, "linux,initrd-start", &rd))
		chosen_set(dtb, "linux,initrd-end", rd + boot_table.initrd_size);
	rect(0, 0, fb_w, fb_h, 0);
	volatile uint64_t *t = (volatile uint64_t *)tramp;
	const volatile uint64_t *c = (const volatile uint64_t *)linux_tramp;
	for (uint64_t i = 0; i < (uint64_t)(linux_tramp_end - linux_tramp) / 8; i++)
		t[i] = c[i];
	dsb();
	__asm__ volatile("ic iallu\n\tdsb sy\n\tisb" ::: "memory");
	register uint64_t x0 __asm__("x0") = dtb;
	register uint64_t x5 __asm__("x5") = dst;
	register uint64_t x6 __asm__("x6") = img;
	register uint64_t x7 __asm__("x7") = dst == img ? 0 : (boot_table.linux_size + 7) / 8;
	register uint64_t x9 __asm__("x9") = dst;
	register uint64_t x10 __asm__("x10") = tramp;
	__asm__ volatile("br x10" :: "r"(x0), "r"(x5), "r"(x6), "r"(x7), "r"(x9), "r"(x10) : "memory");
	for (;;)
		;
}

/* LZ4 legacy frames (lz4 -l): magic, then blocks of [u32 size][LZ4 block]. 0 on a format error. */
static uint64_t lz4_legacy(uintptr_t src, uint64_t n, uintptr_t dst, uint64_t max)
{
	const volatile uint8_t *in = (const volatile uint8_t *)src, *in_end = in + n;
	volatile uint8_t *out = (volatile uint8_t *)dst, *out_end = out + max;
	while (in + 4 <= in_end) {
		uint32_t w = in[0] | in[1] << 8 | in[2] << 16 | (uint32_t)in[3] << 24;
		in += 4;
		if (w == 0x184c2102)		/* a new frame (lz4 writes one per 8 MB group too) */
			continue;
		const volatile uint8_t *b = in, *b_end = in + w;
		if (b_end > in_end)
			return 0;
		while (b < b_end) {
			uint8_t tok = *b++;
			uint64_t lit = tok >> 4;
			if (lit == 15)
				for (uint8_t x = 255; x == 255 && b < b_end; lit += x)
					x = *b++;
			if (b + lit > b_end || out + lit > out_end)
				return 0;
			for (uint64_t i = 0; i < lit; i++)
				*out++ = *b++;
			if (b >= b_end)
				break;		/* the last sequence has literals only */
			uint32_t off = b[0] | b[1] << 8;
			b += 2;
			uint64_t len = tok & 15;
			if (len == 15)
				for (uint8_t x = 255; x == 255 && b < b_end; len += x)
					x = *b++;
			len += 4;
			if (off == 0 || out - off < (volatile uint8_t *)dst || out + len > out_end)
				return 0;
			const volatile uint8_t *m = out - off;
			for (uint64_t i = 0; i < len; i++)
				*out++ = *m++;
		}
		in = b_end;
	}
	return (uint64_t)(out - (volatile uint8_t *)dst);
}

/* Unpack the payload from the ramdisk. 1 with its place, 0 if this image has none or it is bad. */
int menu_payload(uintptr_t dtb, uintptr_t *start, uintptr_t *end)
{
	uint64_t rd;
	if (boot_table.xnu_size == 0 || boot_table.xnu_size > XNU_UNPACK_MAX ||
	    !chosen_get(dtb, "linux,initrd-start", &rd))
		return 0;
	puts_("unpacking the xnu payload ...");
	con_newline();
	uint64_t got = lz4_legacy(rd + boot_table.xnu_off, boot_table.xnu_lz4_size, XNU_UNPACK, XNU_UNPACK_MAX);
	if (got != boot_table.xnu_size) {
		kv("!! lz4: got ", got, 8);
		kv("want ", boot_table.xnu_size, 8);
		con_newline();
		return 0;
	}
	*start = XNU_UNPACK;
	*end = XNU_UNPACK + got;
	return 1;
}

/* Linux can start if its Image is here and its place lies between the shim's end and the Image. */
const char *linux_check(void)
{
	if (boot_table.linux_size == 0)
		return "no Linux Image in this boot image";
	uintptr_t img = (uintptr_t)_head + boot_table.linux_off;
	if (rd32(img + 0x38) != 0x644d5241)		/* "ARM\x64" */
		return "Linux Image header missing";
	uintptr_t dst = linux_dest();
	if (dst > img) {
		kv("head ", (uintptr_t)_head, 9);
		kv("dest ", dst, 9);
		con_newline();
		return "Linux Image below its place";
	}
	return 0;
}
