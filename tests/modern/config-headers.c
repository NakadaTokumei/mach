/* Exercise both do_header() cleanup paths and insertion of a new macro. */
#include <config.h>
#include <assert.h>

static void
check_header(int first, int second)
{
    char line[128];
    int seen_first = 0, seen_second = 0;
    FILE *file = fopen("AMD64/test_option.h", "r");

    assert(file != NULL);
    while (fgets(line, sizeof(line), file) != NULL) {
        char name[64];
        int value;

        assert(sscanf(line, "#define %63s %d", name, &value) == 2);
        if (strcmp(name, "TEST_OPTION") == 0) {
            assert(value == first);
            ++seen_first;
        } else {
            assert(strcmp(name, "NEXTRA") == 0);
            assert(value == second);
            ++seen_second;
        }
    }
    assert(seen_first == 1 && seen_second == 1);
    assert(fclose(file) == 0);
}

int
main(void)
{
    PREFIX = "AMD64";
    object_directory = ".";
    unlink("AMD64/test_option.h");
    do_header(NULL, "test_option", 1);
    do_header("extra", "test_option", 2);
    check_header(1, 2);
    for (int i = 0; i < 100; ++i) {
        do_header(NULL, "test_option", 1);
        check_header(1, 2);
        do_header(NULL, "test_option", 0);
        check_header(0, 0);
        do_header("extra", "test_option", 2);
        do_header(NULL, "test_option", 1);
        check_header(1, 2);
    }
    puts("config header creation, insertion and repeated updates: PASS");
    return 0;
}
