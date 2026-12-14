/* thread-local variables of the executable (local-exec) next to libc's errno, in the main thread and another */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <stdio.h>

__thread int counter = 5;
static __thread char buffer[100] = "tdata";
__thread long zero;

static void *worker(void *arg)
{
	(void)arg;
	counter += 100;
	int own;

	errno = 7;
	own = errno;
	buffer[0] = 'w';
	printf("worker %d %s %ld %d\n", counter, buffer, zero, own);
	return 0;
}

int main(void)
{
	pthread_t t;

	int own;

	counter++;
	errno = 3;
	own = errno;
	pthread_create(&t, 0, worker, 0);
	pthread_join(t, 0);
	printf("main %d %s %ld %d\n", counter, buffer, zero, own);
	return 0;
}
