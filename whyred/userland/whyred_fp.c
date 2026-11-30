/*
 * whyred_fp.dylib: loaded only into LocalStorageFileProvider (kern.exec_inject group
 * "/usr/lib/whyred_fp.dylib LocalStorageFileProvider"). Files "On My iPhone" stays empty on the HFS+
 * root because the provider's APFS ioctls fail with ENOTTY and every item is dropped.
 */
#include <stddef.h>

extern const char *getprogname(void);
extern int open(const char *path, int flags, ...);
extern long write(int fd, const void *buf, unsigned long n);
extern int close(int fd);

/*
 * The provider is sandboxed away from /dev/console and its syslog lines do not show: problems go to a
 * file in its own app group (one level above "File Provider Storage", so Files does not list it).
 */
static void
say(const char *a, const char *b)
{
	int fd = open("/private/var/mobile/Containers/Shared/AppGroup/928922D0-B3B7-4646-B74D-D8A20A5CBA70/whyred_fp.log",
	    0x209, 0644);                       /* O_WRONLY | O_APPEND | O_CREAT */
	if (fd < 0) {
		return;
	}
	const char *parts[] = { a, b, "\n" };
	for (unsigned i = 0; i < 3; i++) {
		size_t n = 0;
		while (parts[i][n]) {
			n++;
		}
		(void)write(fd, parts[i], n);
	}
	close(fd);
}

#define INTERPOSE(mine, theirs) \
	__attribute__((used)) static const struct { const void *replacement, *replacee; } \
	interpose_##theirs __attribute__((section("__DATA,__interpose"))) = { (const void *)mine, (const void *)theirs }

/*
 * Files "On My iPhone": LocalStorageFileProvider (libfssync) asks each item for APFS flags with
 * ffsctl(fd, 0x40084a47, ...), an APFS ('J') ioctl. It accepts EPERM and ENOTSUP as "no flags" and
 * fails the whole item on anything else. The HFS+ root answers ENOTTY, so every item failed
 * ("can't obtain VFSItem ... Inappropriate ioctl for device") and the folder showed empty.
 */
extern int ffsctl(int fd, unsigned long cmd, void *data, unsigned int options);
extern int *__error(void);

static int
my_ffsctl(int fd, unsigned long cmd, void *data, unsigned int options)
{
	int r = ffsctl(fd, cmd, data, options);
	if (r < 0 && *__error() == 25 && ((cmd >> 8) & 0xff) == 'J') {   /* ENOTTY on an APFS ioctl */
		*__error() = 45;                                        /* ENOTSUP */
		static int told;
		if (!told) {
			told = 1;
			say("ffsctl: APFS ioctl ENOTTY answered as ENOTSUP", "");
		}
	}
	return r;
}
INTERPOSE(my_ffsctl, ffsctl);

/*
 * The FileProvider framework's fpfs_* helpers send their APFS ioctls from inside the shared cache, out of
 * reach of the ffsctl interposer above. On ENOTTY these answer as an APFS volume without the flag would.
 */
extern int fpfs_fget_syncroot(int fd, unsigned char *is_root);
extern int fpfs_fget_parent_syncroot(int fd, unsigned long long *root_id);
extern int fpfs_fset_syncroot(int fd, int on);
extern int fpfs_is_evictable(int fd, unsigned char *evictable);

static int
apfs_only(int r)
{
	if (r < 0 && *__error() == 25) {
		static int told;
		if (!told) {
			told = 1;
			say("fpfs: APFS-only ioctl on HFS+ answered as no flag", "");
		}
		return 1;
	}
	return 0;
}

static int
my_fget_syncroot(int fd, unsigned char *is_root)
{
	int r = fpfs_fget_syncroot(fd, is_root);
	if (apfs_only(r)) {
		if (is_root != NULL) {
			*is_root = 0;
		}
		r = 0;
	}
	return r;
}

static int
my_fget_parent_syncroot(int fd, unsigned long long *root_id)
{
	int r = fpfs_fget_parent_syncroot(fd, root_id);
	if (apfs_only(r)) {
		if (root_id != NULL) {
			*root_id = 0;
		}
		r = 0;
	}
	return r;
}

static int
my_fset_syncroot(int fd, int on)
{
	int r = fpfs_fset_syncroot(fd, on);
	return apfs_only(r) ? 0 : r;
}

static int
my_is_evictable(int fd, unsigned char *evictable)
{
	int r = fpfs_is_evictable(fd, evictable);
	if (apfs_only(r)) {
		if (evictable != NULL) {
			*evictable = 0;
		}
		r = 0;
	}
	return r;
}
INTERPOSE(my_fget_syncroot, fpfs_fget_syncroot);
INTERPOSE(my_fget_parent_syncroot, fpfs_fget_parent_syncroot);
INTERPOSE(my_fset_syncroot, fpfs_fset_syncroot);
INTERPOSE(my_is_evictable, fpfs_is_evictable);

/*
 * fpfs_fgetfileattrs (FileProvider, shared cache) calls fpfs_fget_parent_syncroot directly and fails the
 * item when it fails, so the interposers above never see it. In this process only, the "bl ffsctl" in each
 * helper becomes "mov w0, #0": no syscall, errno untouched (a NOP on the error branch left ENOTTY in errno
 * and later code reported it), and the zeroed result reads as "no sync root" / "not evictable". Each word
 * is checked against 20H392 before writing.
 */
extern void *dlsym(void *handle, const char *name);
extern int vm_protect(unsigned int task, unsigned long addr, unsigned long size, int set_max, int prot);
extern unsigned int mach_task_self_;
extern void sys_icache_invalidate(void *start, unsigned long len);

/* 20H392 cache addresses (unslid); the slide comes from fpfs_fset_metadata, which is not interposed. */
#define ANCHOR_UNSLID 0x1a050566cUL          /* fpfs_fset_metadata */

static unsigned long slide;

static void
skip_ioctl(const char *fn, unsigned long unslid, unsigned int want)
{
	unsigned int *insn = (unsigned int *)(unslid + slide);
	if (*insn != want) {
		say("patch: unexpected instruction in ", fn);
		return;
	}
	unsigned long page = (unsigned long)insn & ~0x3fffUL;
	if (vm_protect(mach_task_self_, page, 0x4000, 0, 0x1 | 0x2 | 0x10) != 0) {   /* R | W | COPY */
		say("patch: vm_protect failed for ", fn);
		return;
	}
	*insn = 0x52800000;                                     /* mov w0, #0 */
	vm_protect(mach_task_self_, page, 0x4000, 0, 0x1 | 0x4);       /* R | X */
	sys_icache_invalidate(insn, 4);
}

__attribute__((constructor)) static void
whyred_fp_init(void)
{
	unsigned char *anchor = dlsym((void *)-2, "fpfs_fset_metadata");       /* RTLD_DEFAULT */
	if (anchor == NULL) {
		say("patch: no fpfs_fset_metadata", "");
		return;
	}
	slide = (unsigned long)anchor - ANCHOR_UNSLID;
	skip_ioctl("fpfs_fget_parent_syncroot", 0x1a0504c18UL, 0x9482fe14);
	skip_ioctl("fpfs_fget_syncroot", 0x1a0504bb8UL, 0x9482fe2c);
	skip_ioctl("fpfs_is_evictable", 0x1a052a594UL, 0x948267b5);
	/* APFS directory stats (0xc0284a20 get, 0x80084a02 enable): fpfs_fgethandle accepts only ENOTSUP and
	 * otherwise calls a folder missing, so every folder opened as the root and could not be removed. */
	skip_ioctl("fpfs_pkg_dirstat", 0x1a055efbcUL, 0x9481952b);
	skip_ioctl("fpfs_pkg_enable_dirstat", 0x1a055ef28UL, 0x94819550);
	skip_ioctl("__pkg_fileattrs_update_block_invoke", 0x1a056033cUL, 0x9481904b);
}

