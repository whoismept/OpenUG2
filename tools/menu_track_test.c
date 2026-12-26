#include <assert.h>
#include "main_menu.h"
int main(void) {
    assert(!mm_track_eligible(1, 1, ""));
    assert(!mm_track_eligible(1, 2, "Track"));
    assert(mm_track_eligible(1, 1, "Track"));
    return 0;
}
