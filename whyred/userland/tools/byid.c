/*
 * byid PATH: stat PATH, then look it up again by file ID on its volume (fsgetpath, openbyid_np), the way
 * FileProvider's LocalStorage finds items by identifier. Prints each result and errno.
 */
#include <stddef.h>

extern int stat(const char *path, void *st);
extern int statfs(const char *path, void *st);
extern long fsgetpath(char *buf, unsigned long size, void *fsid, unsigned long long objid);
extern int openbyid_np(void *fsid, void *objid, int flags);
extern int printf(const char *fmt, ...);
extern int *__error(void);
extern int close(int fd);

int
main(int argc, char **argv)
{
	unsigned char st[256], sf[2200];
	if (argc < 2 || stat(argv[1], st) != 0 || statfs(argv[1], sf) != 0) {
		printf("stat/statfs failed errno %d\n", *__error());
		return 1;
	}
	unsigned long long ino = *(unsigned long long *)(st + 8);
	int *fsid = (int *)(sf + 48);
	printf("%s ino %llu fsid %08x:%08x fstype %s\n", argv[1], ino, fsid[0], fsid[1], (char *)(sf + 72));
	char buf[1024];
	long n = fsgetpath(buf, sizeof(buf), fsid, ino);
	if (n < 0) {
		printf("fsgetpath: -1 errno %d\n", *__error());
	} else {
		printf("fsgetpath: %s\n", buf);
	}
	int fd = openbyid_np(fsid, &ino, 0);
	printf("openbyid_np: fd %d errno %d\n", fd, fd < 0 ? *__error() : 0);
	if (fd >= 0) {
		close(fd);
	}
	return 0;
}
