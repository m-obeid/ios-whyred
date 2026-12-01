/* cpuhz: the clock the CPU runs at, from a chain of dependent adds (one a cycle on Kryo 260 Gold) */
#include <stdint.h>

extern int printf(const char *fmt, ...);
typedef struct { uint32_t numer, denom; } mach_timebase_info_data_t;
extern int mach_timebase_info(mach_timebase_info_data_t *);
extern uint64_t mach_absolute_time(void);

int
main(void)
{
	mach_timebase_info_data_t tb;
	mach_timebase_info(&tb);
	for (int round = 0; round < 3; round++) {
		uint64_t x = 0, n = 200000000, t0 = mach_absolute_time();
		for (uint64_t i = 0; i < n; i++) {
			__asm__ volatile("add %0, %0, #1\n add %0, %0, #1\n add %0, %0, #1\n add %0, %0, #1\n"
			    "add %0, %0, #1\n add %0, %0, #1\n add %0, %0, #1\n add %0, %0, #1" : "+r"(x));
		}
		uint64_t t1 = mach_absolute_time();
		double ns = (double)(t1 - t0) * tb.numer / tb.denom;
		printf("%.0f MHz (8 adds a turn, about 1 for the loop)\n", (double)n * 9 / ns * 1000.0);
	}
	return 0;
}
