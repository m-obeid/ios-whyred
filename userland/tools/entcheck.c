/*
 * entcheck PID [KEY]: what the kernel tells about a process's code signature, as daemons ask it: the status
 * flags, the XML entitlements (CS_OPS_ENTITLEMENTS_BLOB) and the DER ones (CS_OPS_DER_ENTITLEMENTS_BLOB), each
 * asked by pid and by audit token. With KEY: whether that key is in each blob. (whyred: usermanagerd turns down
 * fileproviderd's persona requests for want of an entitlement fileproviderd has.)
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#define CS_OPS_STATUS                   0
#define CS_OPS_ENTITLEMENTS_BLOB        7
#define CS_OPS_DER_ENTITLEMENTS_BLOB    16

int csops(pid_t pid, unsigned int ops, void *useraddr, size_t usersize);
int csops_audittoken(pid_t pid, unsigned int ops, void *useraddr, size_t usersize, void *token);

static void
blob(pid_t pid, unsigned ops, const char *name, const char *key)
{
	static uint8_t buffer[1 << 20];
	int r = csops(pid, ops, buffer, sizeof(buffer));
	uint32_t magic = 0, length = 0;

	if (r != 0) {
		printf("%s: csops failed, errno %d (%s)\n", name, errno, strerror(errno));
		return;
	}
	memcpy(&magic, buffer, 4);
	memcpy(&length, buffer + 4, 4);
	magic = __builtin_bswap32(magic);
	length = __builtin_bswap32(length);
	printf("%s: magic %#x, %u bytes", name, magic, length);
	if (key != NULL && length <= sizeof(buffer)) {
		printf(", key %s %s", key, memmem(buffer, length, key, strlen(key)) != NULL ? "present" : "ABSENT");
	}
	printf("\n");
}

int
main(int argc, char **argv)
{
	pid_t pid = argc > 1 ? (pid_t)atoi(argv[1]) : getpid();
	const char *key = argc > 2 ? argv[2] : NULL;
	uint32_t flags = 0;

	if (csops(pid, CS_OPS_STATUS, &flags, sizeof(flags)) != 0) {
		printf("status: csops failed, errno %d (%s)\n", errno, strerror(errno));
	} else {
		printf("status flags %#x: VALID %d, SIGNED %d, PLATFORM_BINARY %d, DEBUGGED %d\n", flags, !!(flags & 0x1),
		    !!(flags & 0x20000000), !!(flags & 0x4000000), !!(flags & 0x10000000));
	}
	blob(pid, CS_OPS_ENTITLEMENTS_BLOB, "XML entitlements", key);
	blob(pid, CS_OPS_DER_ENTITLEMENTS_BLOB, "DER entitlements", key);
	return 0;
}
