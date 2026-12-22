// CFLAGS:
// semctl from inside the guest: IPC_STAT must fill struct semid_ds and nothing behind it, and IPC_SET must
// change only what it is given.
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/sem.h>
#include <time.h>
#include <unistd.h>

static int failures;

static void check(const char *name, long got, long want)
{
	printf("%s: %s (got %ld, want %ld)\n", got == want ? "PASS" : "FAIL", name, got, want);
	failures += got != want;
}

int main(void)
{
	struct { struct semid_ds ds; unsigned char after[256]; } out;
	union semun arg;
	struct sembuf op = { 0, 1, 0 };
	int behind = 0, id = semget(IPC_PRIVATE, 3, IPC_CREAT | 0600);
	time_t now = time(NULL);

	if (id < 0) {
		perror("semget");
		return 2;
	}
	check("semop", semop(id, &op, 1), 0);
	memset(&out, 0xa5, sizeof out);
	arg.buf = &out.ds;
	check("IPC_STAT", semctl(id, 0, IPC_STAT, arg), 0);
	for (size_t i = 0; i < sizeof out.after; i++)
		behind += out.after[i] != 0xa5;
	check("bytes written behind the buffer", behind, 0);
	check("sem_nsems", out.ds.sem_nsems, 3);
	check("uid", out.ds.sem_perm.uid, geteuid());
	check("mode", out.ds.sem_perm.mode & 0777, 0600);
	check("sem_ctime is now", out.ds.sem_ctime >= now - 5 && out.ds.sem_ctime <= now + 60, 1);
	check("sem_otime is now", out.ds.sem_otime >= now - 5 && out.ds.sem_otime <= now + 60, 1);

	out.ds.sem_perm.mode = 0640;
	check("IPC_SET", semctl(id, 0, IPC_SET, arg), 0);
	memset(&out, 0, sizeof out);
	check("IPC_STAT after IPC_SET", semctl(id, 0, IPC_STAT, arg), 0);
	check("uid after IPC_SET", out.ds.sem_perm.uid, geteuid());
	check("gid after IPC_SET", out.ds.sem_perm.gid, getegid());
	check("mode after IPC_SET", out.ds.sem_perm.mode & 0777, 0640);
	arg.val = 7;
	check("SETVAL", semctl(id, 2, SETVAL, arg), 0);
	check("GETVAL", semctl(id, 2, GETVAL, arg), 7);
	check("IPC_RMID", semctl(id, 0, IPC_RMID, arg), 0);
	printf("%d failures\n", failures);
	return failures != 0;
}
