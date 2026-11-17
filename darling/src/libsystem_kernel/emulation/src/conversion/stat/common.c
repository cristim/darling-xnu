// This is needed so stat is not stat64
// On ARM64, only 64-bit inodes are available, so this is not needed/allowed
#if !defined(__aarch64__) && !defined(__arm64__)
#define _DARWIN_NO_64_BIT_INODE
#endif

// NOTE: in this case, platform-include/sys/stat.h is used
#include <sys/stat.h>

#include <darling/emulation/conversion/stat/common.h>
#include <darling/emulation/xnu_syscall/bsd/impl/unistd/getuid.h>
#include <darling/emulation/xnu_syscall/bsd/impl/unistd/getgid.h>

static inline unsigned int dev_linux_to_bsd(unsigned long long ldev)
{
	// Darwin dev_t packs major in bits [31:24] (8 bits) and minor in bits [23:0].
	// Linux majors > 255 are truncated to 8 bits to fit Darwin dev_t ABI.
	unsigned int maj = ((ldev >> 8) & 0xfff) | ((unsigned int)(ldev >> 32) & ~0xfff);
	unsigned int min = (ldev & 0xff) | ((unsigned int)(ldev >> 12) & 0xfff00);
	return (maj << 24) | (min & 0xffffff);
}

void stat_linux_to_bsd(const struct linux_stat* lstat, struct stat* stat)
{
	stat->st_dev = lstat->st_dev;
	stat->st_mode = lstat->st_mode;
	stat->st_nlink = lstat->st_nlink;
	stat->st_ino = lstat->st_ino;
	stat->st_uid = /*lstat->st_uid*/ sys_getuid();
	stat->st_gid = /*lstat->st_gid*/ sys_getgid();
	if (S_ISCHR(lstat->st_mode) || S_ISBLK(lstat->st_mode))
		stat->st_rdev = dev_linux_to_bsd(lstat->st_rdev);
	else
		stat->st_rdev = lstat->st_rdev;
	stat->st_size = lstat->st_size;
	stat->st_blksize = lstat->st_blksize;
	stat->st_blocks = lstat->st_blocks;
	stat->st_atimespec.tv_sec = lstat->st_atime;
	stat->st_atimespec.tv_nsec = lstat->st_atime_nsec;
	stat->st_mtimespec.tv_sec = lstat->st_mtime;
	stat->st_mtimespec.tv_nsec = lstat->st_mtime_nsec;
	stat->st_ctimespec.tv_sec = lstat->st_ctime;
	stat->st_ctimespec.tv_nsec = lstat->st_ctime_nsec;
	stat->st_flags = 0;
}

void stat_linux_to_bsd64(const struct linux_stat* lstat, darling_stat64_t* stat)
{
	stat->st_dev = lstat->st_dev;
	stat->st_mode = lstat->st_mode;
	stat->st_nlink = lstat->st_nlink;
	stat->st_ino = lstat->st_ino;
	stat->st_uid = /*lstat->st_uid*/ sys_getuid();
	stat->st_gid = /*lstat->st_gid*/ sys_getgid();
	if (S_ISCHR(lstat->st_mode) || S_ISBLK(lstat->st_mode))
		stat->st_rdev = dev_linux_to_bsd(lstat->st_rdev);
	else
		stat->st_rdev = lstat->st_rdev;
	stat->st_size = lstat->st_size;
	stat->st_blksize = lstat->st_blksize;
	stat->st_blocks = lstat->st_blocks;
	stat->st_atimespec.tv_sec = lstat->st_atime;
	stat->st_atimespec.tv_nsec = lstat->st_atime_nsec;
	stat->st_mtimespec.tv_sec = lstat->st_mtime;
	stat->st_mtimespec.tv_nsec = lstat->st_mtime_nsec;
	stat->st_ctimespec.tv_sec = lstat->st_ctime;
	stat->st_ctimespec.tv_nsec = lstat->st_ctime_nsec;
	stat->st_flags = 0;
}

// MNT_LOCAL (bsd/sys/mount.h): "filesystem is stored locally". SQLite (os_unix.c autoProxy) switches every database on a
// non-MNT_LOCAL filesystem to proxy locking, whose dotlock directories survive a killed process. Linux has no such flag,
// so derive it from the filesystem magic (linux/magic.h, Lustre's from its sources): network filesystems are remote,
// everything else is local. GUESS: FUSE mounts are reported local.
static int linux_fs_is_remote(long f_type)
{
	switch ((unsigned long)f_type & 0xffffffffUL)
	{
		case 0x6969:     // NFS_SUPER_MAGIC
		case 0x517B:     // SMB_SUPER_MAGIC
		case 0xFE534D42: // SMB2_MAGIC_NUMBER
		case 0xFF534D42: // CIFS_MAGIC_NUMBER
		case 0x73757245: // CODA_SUPER_MAGIC
		case 0x5346414F: // AFS_SUPER_MAGIC
		case 0x00C36400: // CEPH_SUPER_MAGIC
		case 0x01021997: // V9FS_MAGIC
		case 0x6B414653: // AFS_FS_MAGIC (kernel AFS client)
		case 0x564C:     // NCP_SUPER_MAGIC
		case 0x0BD00BD0: // LL_SUPER_MAGIC (Lustre)
			return 1;
		default:
			return 0;
	}
}

static unsigned int statfs_flags_linux_to_bsd(long linux_flags, long f_type)
{
	unsigned int bsd_flags = 0;

	#define LINUX_ST_RDONLY      0x0001
	#define LINUX_ST_NOSUID      0x0002
	#define LINUX_ST_NODEV       0x0004
	#define LINUX_ST_NOEXEC      0x0008
	#define LINUX_ST_SYNCHRONOUS 0x0010

	#define BSD_MNT_RDONLY       0x00000001
	#define BSD_MNT_SYNCHRONOUS  0x00000002
	#define BSD_MNT_NOEXEC       0x00000004
	#define BSD_MNT_NOSUID       0x00000008
	#define BSD_MNT_NODEV        0x00000010
	#define BSD_MNT_LOCAL        0x00001000

	if (linux_flags & LINUX_ST_RDONLY)
		bsd_flags |= BSD_MNT_RDONLY;
	if (linux_flags & LINUX_ST_SYNCHRONOUS)
		bsd_flags |= BSD_MNT_SYNCHRONOUS;
	if (linux_flags & LINUX_ST_NOEXEC)
		bsd_flags |= BSD_MNT_NOEXEC;
	if (linux_flags & LINUX_ST_NOSUID)
		bsd_flags |= BSD_MNT_NOSUID;
	if (linux_flags & LINUX_ST_NODEV)
		bsd_flags |= BSD_MNT_NODEV;
	if (!linux_fs_is_remote(f_type))
		bsd_flags |= BSD_MNT_LOCAL;

	return bsd_flags;
}

void statfs_linux_to_bsd(const struct linux_statfs64* lstat, struct bsd_statfs* stat)
{
	// Fields Linux has no value for (f_owner, f_fssubtype, f_iosize, ...) must not keep the caller's old buffer contents.
	__builtin_memset(stat, 0, sizeof(*stat));
	stat->f_type = lstat->f_type;
	stat->f_bsize = lstat->f_bsize;
	stat->f_blocks = lstat->f_blocks;
	stat->f_bfree = lstat->f_bfree;
	stat->f_bavail = lstat->f_bavail;
	stat->f_files = lstat->f_files;
	stat->f_ffree = lstat->f_ffree;
	stat->f_fsid = lstat->f_fsid;
	stat->f_flags = statfs_flags_linux_to_bsd(lstat->f_flags, lstat->f_type);
}

void statfs_linux_to_bsd64(const struct linux_statfs64* lstat, struct bsd_statfs64* stat)
{
	__builtin_memset(stat, 0, sizeof(*stat));
	stat->f_type = lstat->f_type;
	stat->f_bsize = lstat->f_bsize;
	stat->f_blocks = lstat->f_blocks;
	stat->f_bfree = lstat->f_bfree;
	stat->f_bavail = lstat->f_bavail;
	stat->f_files = lstat->f_files;
	stat->f_ffree = lstat->f_ffree;
	stat->f_fsid = lstat->f_fsid;
	stat->f_flags = statfs_flags_linux_to_bsd(lstat->f_flags, lstat->f_type);
}
