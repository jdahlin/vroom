/* Unit test of common/archive-reader.h: long names as GNU's ar and Microsoft's lib end them, a BSD name, padding, damage. */
#include <stdio.h>
#include <string.h>
#include "check.h"
#include "common/archive-reader.h"

static char archive[1024];
static size_t archive_size;

static void member_add(const char *name, const char *data, size_t size)
{
	archive_size += (size_t)snprintf(archive + archive_size, 61, "%-16s%-12d%-6d%-6d%-8d%-10zu`\n", name, 0, 0, 0, 0, size);
	memcpy(archive + archive_size, data, size);
	archive_size += size;
	if (size & 1)
		archive[archive_size++] = '\n';
}

static int name_is(const common::ArchiveMember *member, const char *name)
{
	return member->name && member->name_length == strlen(name) && !memcmp(member->name, name, member->name_length);
}

/* two long names in the table names, then a short one */
static void long_names_check(const char *names, size_t size, const char *second)
{
	common::ArchiveCursor cursor;
	common::ArchiveMember member;

	memcpy(archive, "!<arch>\n", 8);
	archive_size = 8;
	member_add("//", names, size);
	member_add("/0", "abc", 3);
	member_add(second, "de", 2);
	member_add("short.obj/", "f", 1);
	member_add("/999", "g", 1);
	CHECK(common::archive_format_detect(archive, archive_size) == common::ArchiveFormat::Regular);
	common::archive_cursor_init(&cursor, archive, archive_size);
	CHECK(common::archive_member_next(&cursor, &member) && member.kind == common::ArchiveMemberKind::LongNames);
	common::archive_cursor_advance(&cursor, &member);
	CHECK(common::archive_member_next(&cursor, &member) && name_is(&member, "a_name_that_is_long.obj"));
	CHECK(member.header_valid && member.data_fits && member.size == 3 && !memcmp(member.data, "abc", 3));
	common::archive_cursor_advance(&cursor, &member);
	CHECK(common::archive_member_next(&cursor, &member) && name_is(&member, "another_long_name.obj"));
	common::archive_cursor_advance(&cursor, &member);
	CHECK(common::archive_member_next(&cursor, &member) && name_is(&member, "short.obj"));
	common::archive_cursor_advance(&cursor, &member);
	CHECK(common::archive_member_next(&cursor, &member) && !member.name); /* past the table */
	common::archive_cursor_advance(&cursor, &member);
	CHECK(!common::archive_member_next(&cursor, &member));
}

int main(void)
{
	static const char gnu[] = "a_name_that_is_long.obj/\nanother_long_name.obj/\n";
	static const char microsoft[] = "a_name_that_is_long.obj\0another_long_name.obj";
	common::ArchiveCursor cursor;
	common::ArchiveMember member;

	long_names_check(gnu, sizeof gnu - 1, "/25");
	long_names_check(microsoft, sizeof microsoft, "/24");

	archive_size = 8;
	member_add("#1/4", "namedata", 8);
	common::archive_cursor_init(&cursor, archive, archive_size);
	CHECK(common::archive_member_next(&cursor, &member) && name_is(&member, "name") && member.size == 4 && !memcmp(member.data, "data", 4));
	common::archive_cursor_init(&cursor, archive, archive_size - 1);
	CHECK(common::archive_member_next(&cursor, &member) && !member.data_fits);
	archive[8 + 58] = 'x';
	CHECK(common::archive_member_next(&cursor, &member) && !member.header_valid);
	common::archive_cursor_init(&cursor, archive, 8 + 59);
	CHECK(!common::archive_member_next(&cursor, &member));
	return check_failures;
}
