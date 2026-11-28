/*
 * astctest OUT.astc: encode a 64x64 picture of one light grey (242,242,247) to ASTC with ImageIO (Apple's libate),
 * write the result, decode it again with ImageIO and print a pixel. (whyred: app switcher cards came out one flat
 * pink, (179,77,179), from correct snapshots, and SpringBoard logs at_encoder_decompress_texels returned -3.)
 */
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <stdio.h>
#include <string.h>

int
main(int argc, char **argv)
{
	enum { W = 64, H = 64 };
	static uint8_t pixels[W * H * 4];
	const char *out = argc > 1 ? argv[1] : "/var/root/astctest.ktx";

	for (int i = 0; i < W * H; i++) {
		pixels[4 * i] = 242;            /* R, G, B, A (premultiplied last, opaque) */
		pixels[4 * i + 1] = 242;
		pixels[4 * i + 2] = 247;
		pixels[4 * i + 3] = 255;
	}
	CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
	CGContextRef context = CGBitmapContextCreate(pixels, W, H, 8, W * 4, space, kCGImageAlphaPremultipliedLast);
	CGImageRef image = CGBitmapContextCreateImage(context);
	CFMutableDataRef data = CFDataCreateMutable(NULL, 0);
	const char *types[] = { "org.khronos.ktx", "public.astc", "org.khronos.astc", NULL };

	for (int t = 0; types[t] != NULL; t++) {
		CFStringRef type = CFStringCreateWithCString(NULL, types[t], kCFStringEncodingUTF8);
		CGImageDestinationRef destination = CGImageDestinationCreateWithData(data, type, 1, NULL);

		CFRelease(type);
		if (destination == NULL) {
			printf("type %s: no destination\n", types[t]);
			continue;
		}
		CGImageDestinationAddImage(destination, image, NULL);
		bool ok = CGImageDestinationFinalize(destination);
		CFRelease(destination);
		printf("type %s: finalize %d, %ld bytes\n", types[t], ok, (long)CFDataGetLength(data));
		if (!ok || CFDataGetLength(data) == 0) {
			continue;
		}
		FILE *file = fopen(out, "w");
		if (file != NULL) {
			fwrite(CFDataGetBytePtr(data), 1, (size_t)CFDataGetLength(data), file);
			fclose(file);
			printf("written to %s\n", out);
		}
		CGImageSourceRef source = CGImageSourceCreateWithData(data, NULL);
		CGImageRef back = source != NULL ? CGImageSourceCreateImageAtIndex(source, 0, NULL) : NULL;
		if (back != NULL) {
			static uint8_t again[W * H * 4];
			CGContextRef c2 = CGBitmapContextCreate(again, W, H, 8, W * 4, space, kCGImageAlphaPremultipliedLast);
			CGContextDrawImage(c2, CGRectMake(0, 0, W, H), back);
			printf("decoded by ImageIO: %u %u %u %u (want 242 242 247 255)\n", again[0], again[1], again[2], again[3]);
			CGContextRelease(c2);
			CGImageRelease(back);
		} else {
			printf("decoded by ImageIO: no image\n");
		}
		if (source != NULL) {
			CFRelease(source);
		}
		break;
	}
	return 0;
}
