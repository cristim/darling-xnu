# statfs_flags_linux_to_bsd reports MNT_LOCAL for local filesystems and not for network ones, by f_type
# (SQLite's autoProxy uses proxy locking on a filesystem without MNT_LOCAL). The actual functions are compiled
# natively with synthetic f_type values.
# Usage: ruby darling/tests/statfs-mnt-local.rb [path/to/common.c]
require 'tmpdir'
path = ARGV[0] || File.expand_path('../src/libsystem_kernel/emulation/src/conversion/stat/common.c', __dir__)
source = File.read(path)
first = source.index('static int linux_fs_is_remote') or abort 'linux_fs_is_remote not found'
last = source.index("return bsd_flags;\n}", first) or abort 'statfs_flags_linux_to_bsd not found'
code = source[first...(last + "return bsd_flags;\n}".size)]
program = <<~C
  #include <stdio.h>
  #{code}
  static int failed;
  #define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\\n", __LINE__, #c); failed = 1; } } while (0)
  #define LOCAL(type) (statfs_flags_linux_to_bsd(0, (long)(type)) & BSD_MNT_LOCAL)
  int main(void) {
      /* network filesystems: not local (linux/magic.h) */
      long remote[] = { 0x6969, 0x517B, 0xFE534D42L, 0xFF534D42L, 0x73757245, 0x5346414F, 0x00C36400, 0x01021997,
                        0x6B414653, 0x564C, 0x0BD00BD0 };
      for (unsigned i = 0; i < sizeof remote / sizeof *remote; i++) {
          CHECK(!LOCAL(remote[i]));
          CHECK(!LOCAL(remote[i] | (0xFFFFFFFFL << 32)));   /* a sign-extended 32-bit magic */
      }
      /* local ones: ext4, tmpfs, btrfs, xfs, overlayfs, proc, and FUSE (a GUESS, see the source) */
      long local[] = { 0xEF53, 0x01021994, 0x9123683EL, 0x58465342, 0x794C7630, 0x9FA0, 0x65735546 };
      for (unsigned i = 0; i < sizeof local / sizeof *local; i++)
          CHECK(LOCAL(local[i]));
      /* the other flags still come through, with and without MNT_LOCAL */
      CHECK(statfs_flags_linux_to_bsd(LINUX_ST_RDONLY | LINUX_ST_NOSUID, 0xEF53) == (BSD_MNT_RDONLY | BSD_MNT_NOSUID | BSD_MNT_LOCAL));
      CHECK(statfs_flags_linux_to_bsd(LINUX_ST_NODEV | LINUX_ST_NOEXEC, 0x6969) == (BSD_MNT_NODEV | BSD_MNT_NOEXEC));
      puts(failed ? "FAIL" : "PASS: network filesystem types are not MNT_LOCAL, local ones are, other flags unchanged");
      return failed;
  }
C
Dir.mktmpdir('statfs-mnt-local') do |tmp|
  input = File.join(tmp, 't.c'); output = File.join(tmp, 't')
  File.write(input, program)
  abort 'compile failed' unless system(ENV.fetch('CC', 'clang'), '-O1', '-Wall', input, '-o', output)
  abort 'statfs MNT_LOCAL check failed' unless system(output, rlimit_core: 0)
end
