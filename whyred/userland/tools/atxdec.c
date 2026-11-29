/*
 * atxdec FILE: decode an image file with ImageIO as SpringBoard does (CGImageSource, then draw into an 8-bit
 * bitmap) and print a few pixels. whyred: poster snapshots (AAPL ASTC .atx) come out magenta, the ASTC error colour.
 */
typedef const void *CFTypeRef;
typedef const struct __CFString *CFStringRef;
typedef const struct __CFURL *CFURLRef;
typedef struct CGImageSource *CGImageSourceRef;
typedef struct CGImage *CGImageRef;
typedef struct CGContext *CGContextRef;
typedef struct CGColorSpace *CGColorSpaceRef;
typedef struct { double x, y, w, h; } CGRect;

extern CFStringRef CFStringCreateWithCString(const void *alloc, const char *s, unsigned int encoding);
extern CFURLRef CFURLCreateWithFileSystemPath(const void *alloc, CFStringRef path, long style, unsigned char dir);
extern CGImageSourceRef CGImageSourceCreateWithURL(CFURLRef url, const void *options);
extern CFStringRef CGImageSourceGetType(CGImageSourceRef source);
extern unsigned long CGImageSourceGetCount(CGImageSourceRef source);
extern int CGImageSourceGetStatus(CGImageSourceRef source);
extern CGImageRef CGImageSourceCreateImageAtIndex(CGImageSourceRef source, unsigned long index, const void *options);
extern unsigned long CGImageGetWidth(CGImageRef image);
extern unsigned long CGImageGetHeight(CGImageRef image);
extern unsigned long CGImageGetBitsPerPixel(CGImageRef image);
extern unsigned int CGImageGetBitmapInfo(CGImageRef image);
extern CGColorSpaceRef CGColorSpaceCreateDeviceRGB(void);
extern CGContextRef CGBitmapContextCreate(void *data, unsigned long w, unsigned long h, unsigned long bpc,
    unsigned long row, CGColorSpaceRef space, unsigned int info);
extern void CGContextDrawImage(CGContextRef c, CGRect rect, CGImageRef image);
extern int CFStringGetCString(CFStringRef s, char *buffer, long size, unsigned int encoding);
extern void *calloc(unsigned long n, unsigned long size);
extern int printf(const char *fmt, ...);

int
main(int argc, char **argv)
{
	if (argc < 2) {
		printf("usage: atxdec FILE\n");
		return 2;
	}
	CFURLRef url = CFURLCreateWithFileSystemPath(0, CFStringCreateWithCString(0, argv[1], 0x08000100), 0, 0);
	CGImageSourceRef source = CGImageSourceCreateWithURL(url, 0);
	char type[128] = "?";

	if (source == 0) {
		printf("no source\n");
		return 1;
	}
	if (CGImageSourceGetType(source) != 0) {
		CFStringGetCString(CGImageSourceGetType(source), type, sizeof(type), 0x08000100);
	}
	printf("type %s, %lu images, status %d\n", type, CGImageSourceGetCount(source), CGImageSourceGetStatus(source));
	CGImageRef image = CGImageSourceCreateImageAtIndex(source, 0, 0);
	if (image == 0) {
		printf("no image\n");
		return 1;
	}
	unsigned long w = CGImageGetWidth(image), h = CGImageGetHeight(image);
	printf("image %lu x %lu, %lu bits a pixel, bitmap info %#x\n", w, h, CGImageGetBitsPerPixel(image),
	    CGImageGetBitmapInfo(image));
	unsigned char *pixels = calloc(w * h, 4);
	CGContextRef context = CGBitmapContextCreate(pixels, w, h, 8, w * 4, CGColorSpaceCreateDeviceRGB(),
	    1 /* premultiplied last */);
	CGContextDrawImage(context, (CGRect){ 0, 0, (double)w, (double)h }, image);
	unsigned long at[4][2] = { { w / 10, h / 10 }, { w / 2, h / 2 }, { w * 9 / 10, h * 9 / 10 }, { w - 1, h - 1 } };
	for (int i = 0; i < 4; i++) {
		unsigned char *p = pixels + 4 * (at[i][1] * w + at[i][0]);
		printf("pixel %lu,%lu: %u %u %u %u\n", at[i][0], at[i][1], p[0], p[1], p[2], p[3]);
	}
	return 0;
}
