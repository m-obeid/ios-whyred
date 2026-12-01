/* surfbw: how fast the CPU reads an IOSurface's memory, against calloc memory (eagl's surface sums) */
#include <stddef.h>
#include <stdint.h>

extern int printf(const char *fmt, ...);
extern int atoi(const char *);
extern void *calloc(size_t, size_t);
typedef struct { uint32_t numer, denom; } mach_timebase_info_data_t;
extern int mach_timebase_info(mach_timebase_info_data_t *);
extern uint64_t mach_absolute_time(void);

typedef const void *CFTypeRef;
typedef void *CFMutableDictionaryRef;
typedef void *IOSurfaceRef;
extern const char kCFTypeDictionaryKeyCallBacks[], kCFTypeDictionaryValueCallBacks[];
CFMutableDictionaryRef CFDictionaryCreateMutable(void *, long, const void *, const void *);
void CFDictionarySetValue(CFMutableDictionaryRef, const void *, const void *);
CFTypeRef CFStringCreateWithCString(void *, const char *, uint32_t);
CFTypeRef CFNumberCreate(void *, long, const void *);
IOSurfaceRef IOSurfaceCreate(CFMutableDictionaryRef);
int IOSurfaceLock(IOSurfaceRef, uint32_t, uint32_t *);
int IOSurfaceUnlock(IOSurfaceRef, uint32_t, uint32_t *);
void *IOSurfaceGetBaseAddress(IOSurfaceRef);
size_t IOSurfaceGetAllocSize(IOSurfaceRef);
uint32_t IOSurfaceGetID(IOSurfaceRef);

static void
set(CFMutableDictionaryRef d, const char *key, int value)
{
	CFDictionarySetValue(d, CFStringCreateWithCString(NULL, key, 0x08000100), CFNumberCreate(NULL, 3, &value));
}

static double
read_mbps(const uint8_t *base, size_t size)
{
	mach_timebase_info_data_t tb;
	uint64_t sum = 0, word, t0, t1;

	mach_timebase_info(&tb);
	t0 = mach_absolute_time();
	for (int pass = 0; pass < 4; pass++) {
		uint64_t a = 0, b = 0, c = 0, e = 0;
		for (size_t at = 0; at + 64 <= size; at += 64) {
			const uint64_t *w = (const uint64_t *)(base + at);
			a += w[0] ^ w[4];
			b += w[1] ^ w[5];
			c += w[2] ^ w[6];
			e += w[3] ^ w[7];
		}
		word = a + b + c + e;
		sum += word;
	}
	t1 = mach_absolute_time();
	double us = (double)(t1 - t0) * tb.numer / tb.denom / 1000.0;
	if (sum == 42) {
		printf("!");
	}
	return 4.0 * (double)size / us;
}

int
main(int argc, char **argv)
{
	int width = argc > 1 ? atoi(argv[1]) : 1125, height = argc > 2 ? atoi(argv[2]) : 2436;
	CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, kCFTypeDictionaryKeyCallBacks, kCFTypeDictionaryValueCallBacks);

	set(d, "IOSurfaceWidth", width);
	set(d, "IOSurfaceHeight", height);
	set(d, "IOSurfaceBytesPerElement", 4);
	set(d, "IOSurfacePixelFormat", 0x42475241);    /* 'BGRA' */
	IOSurfaceRef s = IOSurfaceCreate(d);
	if (s == NULL) {
		printf("IOSurfaceCreate failed\n");
		return 1;
	}
	size_t size = IOSurfaceGetAllocSize(s);
	IOSurfaceLock(s, 0, NULL);
	uint8_t *base = IOSurfaceGetBaseAddress(s);
	for (size_t at = 0; at < size; at += 64) {
		base[at] = (uint8_t)at;
	}
	printf("surface %u, %zu bytes at %p: read %.0f MB/s\n", IOSurfaceGetID(s), size, base, read_mbps(base, size));
	IOSurfaceUnlock(s, 0, NULL);
	uint8_t *plain = calloc(1, size);
	for (size_t at = 0; at < size; at += 64) {
		plain[at] = (uint8_t)at;
	}
	printf("calloc, %zu bytes: read %.0f MB/s\n", size, read_mbps(plain, size));
	for (size_t small = 16384; small <= size; small *= 4) {
		double best = 0;
		for (int k = 0; k < 20; k++) {
			double r = read_mbps(plain, small);
			best = r > best ? r : best;
		}
		printf("calloc, first %zu bytes again and again: read %.0f MB/s\n", small, best);
	}
	return 0;
}
