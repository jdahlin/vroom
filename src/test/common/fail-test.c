/* Unit test of common/fail.h with what port/failure.cpp installs: a part that fails writes its message to the
   job's descriptor and gives back the locks it took, not the ones held before it. */
#include <string.h>

#include "check.h"
#include "common/fail.h"
#include "port/fd.h"
#include "port/sync.h"

static port::Mutex outer_lock = PORT_MUTEX_INIT;
static port::Mutex inner_lock = PORT_MUTEX_INIT;

static void fails(void *)
{
	port::mutex_lock(&inner_lock);
	common::job_fail("too many of them");
}

static void is_wrong(void *)
{
	common::vbug("some-file.cpp", 7, "impossible");
}

int main(void)
{
	char path[256], text[512] = "";
	jmp_buf leave;
	const int fd = port::file_temporary("fail-test", path, sizeof path);

	CHECK(fd >= 0);
	if (setjmp(leave)) {
		CHECK(!"a part's failure left the job");
		return check_failures;
	}
	common::job_jb = &leave;
	common::job_fail_fd = fd;

	port::mutex_lock(&outer_lock);
	CHECK(!common::job_try(fails, nullptr));
	CHECK(common::job_jb == &leave);
	CHECK(port::mutexes_held() == 1);
	CHECK(port::mutex_trylock(&inner_lock));
	port::mutex_unlock(&inner_lock);
	port::mutex_unlock(&outer_lock);

	CHECK(!common::job_try(is_wrong, nullptr));
	CHECK(common::job_failure_status() == common::internal_error_status);
	CHECK(common::job_failure_status() == 1);

	CHECK(port::file_seek(fd, 0, SEEK_SET) == 0);
	CHECK(port::file_read_bytes(fd, text, sizeof text - 1) > 0);
	CHECK(!strcmp(text, "vcc: error: too many of them\n"
	                    "vcc: internal error: some-file.cpp:7: impossible (this is a bug in vcc)\n"));
	port::file_temporary_close(fd, path);
	return check_failures;
}
