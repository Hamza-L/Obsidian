#include "o_test.h"
#include "o_file.h"

#include "core/o_typedefs.h"

#include <stdio.h>
#include <string.h>

static const char *k_file_path = "build/test_o_file.tmp";
static const char k_payload[] = "obsidian\nfile\n";

void test_o_file(void) {
    FILE *f = fopen(k_file_path, "wb");
    CHECK(f != NULL);
    if (!f) return;
    fwrite(k_payload, 1, sizeof k_payload - 1, f);
    fclose(f);

    size_t size = 0;
    file_read(k_file_path, NULL, &size);
    CHECK(size == sizeof k_payload - 1);

    u8 buffer[64] = {0};
    size = sizeof buffer;
    file_read(k_file_path, buffer, &size);
    CHECK(size == sizeof k_payload - 1);
    CHECK(memcmp(buffer, k_payload, size) == 0);

    size = 4;
    memset(buffer, 0, sizeof buffer);
    file_read(k_file_path, buffer, &size);
    CHECK(size == 4);
    CHECK(memcmp(buffer, "obsi", 4) == 0);
    CHECK(buffer[4] == 0);

    size = 123;
    file_read("build/does_not_exist.tmp", NULL, &size);
    CHECK(size == 0);

    remove(k_file_path);
}
