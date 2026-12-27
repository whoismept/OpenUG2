#ifndef OPENUG2_HOST_RESULT_CAPTION_H
#define OPENUG2_HOST_RESULT_CAPTION_H
#include <stddef.h>
#include <stdio.h>
enum { HOST_FAIL_KNOCKOUT = 3, HOST_FAIL_INVALID_RESULT = 4 };
static inline void host_result_caption(char *out, size_t cap, int failed, int place, int count) {
    if (failed == HOST_FAIL_KNOCKOUT) snprintf(out,cap,"KNOCKED OUT P%d/%d",place,count);
    else if (failed == HOST_FAIL_INVALID_RESULT) snprintf(out,cap,"INVALID RESULT");
    else if (failed) snprintf(out,cap,"%s",failed==1 ? "ENGINE BLOWN" : "WRECKED");
    else snprintf(out,cap,"P%d/%d",place,count);
}
#endif
