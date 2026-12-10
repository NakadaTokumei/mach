/* Regression test for repeated formatting of the same va_list. */
#include <assert.h>
#include <stdlib.h>
#include <mach/message.h>
#include "write.h"
#include "utils.h"

int
main(void)
{
    ipc_type_t type = {0};
    char *output = NULL;
    size_t size = 0;
    FILE *file = open_memstream(&output, &size);

    assert(file != NULL);
    type.itStruct = TRUE;
    WriteCopyType(file, &type, "%s", "/* %s */ %s(%s)",
                  "target", "convert", "source");
    WriteCopyType(file, &type, "/* %d */ OutP->%s", "In%dP->%s",
                  3, "field");
    WritePackMsgType(file, &type, d_NO, FALSE, FALSE,
                     "InP->%s", "/* %s */ %s", "field", "type");
    assert(fclose(file) == 0);
    assert(strcmp(output, "\ttarget = convert(source);\n"
                          "\tOutP->field = In3P->field;\n"
                          "\tInP->field = type;\n") == 0);
    free(output);
    puts("MIG shared va_list formatting: PASS");
    return 0;
}
