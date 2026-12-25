/* Unit test of port/file.h: mapping, reading, writing and joining paths in a scratch directory; errors keep errno and nothing fails the job. */
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#ifndef _WIN32
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#else
#include <direct.h>
#include <process.h>
#endif
#include "check.h"
#include "port/file.h"

#ifndef _WIN32
static volatile sig_atomic_t interrupted;
static void on_alarm(int sig) { (void)sig; interrupted++; }
#endif

/* a fresh directory under the system's temporary one, its path in dir */
static bool scratch_directory(char *dir, size_t size)
{
#ifdef _WIN32
	const char *temp = getenv("TEMP");

	snprintf(dir, size, "%s\\vcc-file-test-%d", temp ? temp : ".", _getpid());
	_mkdir(dir);
	return true;
#else
	const char *temp = getenv("TMPDIR"); /* vtest --tests removes its own */

	if (!temp || !*temp)
		temp = "/tmp";
	snprintf(dir, size, "%s/vcc-file-test-XXXXXX", temp);
	return mkdtemp(dir) != NULL;
#endif
}

int main(void)
{
	char dir[256], path[256];
#ifndef _WIN32
	char big[1 << 16];
#endif
	port::FileMapping m;
	port::FileStat st;
	size_t n;
	char *data;
	int fd;

	CHECK(scratch_directory(dir, sizeof dir));
	port::Directory directory(dir);
	CHECK(directory);
	port::Dir dfd = directory.dir();

	CHECK(port::vpath_join(dir, "a.txt", path, sizeof path) && !strncmp(path, dir, strlen(dir)) && !strcmp(path + strlen(dir), "/a.txt"));
	CHECK(port::vpath_join("/x/", "y", path, sizeof path) && !strcmp(path, "/x/y"));
	CHECK(port::vpath_join("/x", "/abs", path, sizeof path) && !strcmp(path, "/abs"));
	CHECK(port::vpath_join("", "rel", path, sizeof path) && !strcmp(path, "rel"));
	CHECK(!port::vpath_join("/abcdef", "ghi", path, 11) && port::vpath_join("/abcdef", "ghi", path, 12));

	/* write, then read, map */
	CHECK(port::vpath_join(dir, "a.txt", path, sizeof path));
	fd = port::file_open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	CHECK(fd >= 0 && port::file_write_all(fd, "hello", 5) && port::file_write_all(fd, "", 0) && port::file_write_all(fd, " world", 6));
	port::file_close(fd);
	data = static_cast<char *>(port::file_read(dfd, "a.txt", &n));
	CHECK(data && n == 11 && !strcmp(data, "hello world"));
	free(data);
	CHECK(port::file_map_at(dfd, "a.txt", &m) && m.n == 11 && !memcmp(m.p, "hello world", 11));
	port::file_unmap(&m);
	CHECK(port::file_map(path, &m, &st) && m.n == 11 && st.st_size == 11);
	{
		port::MappedFile again;
		static_cast<port::FileMapping &>(again) = m;
		CHECK(again.p[0] == 'h');
	}

	/* empty file: no mapping, still success */
	fd = port::file_open((port::vpath_join(dir, "empty", path, sizeof path), path), O_WRONLY | O_CREAT, 0600);
	port::file_close(fd);
	CHECK(port::file_map_at(dfd, "empty", &m) && m.p == NULL && m.n == 0);
	data = static_cast<char *>(port::file_read(dfd, "empty", &n));
	CHECK(data && n == 0 && data[0] == 0);
	free(data);

	/* errors: errno kept, nothing aborts */
	errno = 0;
	CHECK(!port::file_map_at(dfd, "missing", &m) && errno == ENOENT && m.p == NULL);
	errno = 0;
	CHECK(port::file_read(dfd, "missing", &n) == NULL && errno == ENOENT && n == 0);
	errno = 0;
	CHECK(!port::file_map("/nonexistent/x", &m, &st) && errno == ENOENT);
	errno = 0;
	CHECK(!port::file_write_all(-1, "x", 1) && errno == EBADF);

#ifndef _WIN32
	/* a write to a pipe larger than its buffer, with signals interrupting it: all bytes arrive, written as one range or as many */
	for (int chunked = 0; chunked < 2; chunked++) {
		int pfd[2];
		struct sigaction sa = { .sa_handler = on_alarm };
		pid_t child;
		size_t total = 0, want = 4 << 20;
		char *src = static_cast<char *>(malloc(want));

		memset(src, 'x', want);
		sigaction(SIGUSR1, &sa, NULL);	/* no SA_RESTART: write returns EINTR */
		CHECK(pipe(pfd) == 0);
		child = fork();
		if (child == 0) {
			close(pfd[1]);
			while (1) {
				ssize_t r = read(pfd[0], big, sizeof big);

				if (r <= 0)
					break;
				total += (size_t)r;
				usleep(1000); /* (slow enough that signals reach every write) */
			}
			_exit(total == want ? 0 : 1);
		}
		close(pfd[0]);
		{
			pid_t killer = fork();

			if (killer == 0) {
				for (int i = 0; i < 200; i++) {
					kill(getppid(), SIGUSR1);
					usleep(500);
				}
				_exit(0);
			}
			if (chunked) {
				/* (each larger than the pipe, so that a chunk is cut more than once) */
				port::FileChunk chunks[4];

				for (size_t i = 0; i < 4; i++)
					chunks[i] = { .data = src + i * (want / 4), .length = want / 4 };
				CHECK(port::file_write_chunks(pfd[1], chunks, 4));
			} else {
				CHECK(port::file_write_all(pfd[1], src, want));
			}
			if (!interrupted)
				fprintf(stderr, "note: no signal interrupted the write\n");
			waitpid(killer, NULL, 0);
		}
		close(pfd[1]);
		{
			int status = 0;

			waitpid(child, &status, 0);
			CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
		}
		free(src);
	}
#endif

	{
		char cmd[300];

#ifdef _WIN32
		snprintf(cmd, sizeof cmd, "rmdir /s /q \"%s\"", dir);
#else
		snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
#endif
		CHECK(system(cmd) == 0);
	}
	return check_failures;
}
