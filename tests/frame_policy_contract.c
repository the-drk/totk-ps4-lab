#include "frame_policy.h"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"frame policy line %d: %s\n",__LINE__,#x); return 1; } } while (0)
int main(void) {
    LabFramePolicy p; lab_frame_policy_init(&p);
    CHECK(p.width==1280 && p.height==720 && p.ui_width==1920 && p.ui_height==1080);
    for (unsigned i=0;i<7;i++) CHECK(!lab_frame_policy_update(&p,40,1));
    CHECK(lab_frame_policy_update(&p,40,1)); CHECK(p.width==960 && p.height==540 && p.ui_width==1920);
    for (unsigned i=0;i<44;i++) CHECK(!lab_frame_policy_update(&p,20,0));
    CHECK(lab_frame_policy_update(&p,20,0)); CHECK(p.width==1280 && p.height==720);
    for (unsigned i=0;i<8;i++) CHECK(!lab_frame_policy_update(&p,40,0));
    CHECK(!lab_frame_policy_update(&p,33.333,1));
    puts("PASS frame policy hysteresis and UI invariant"); return 0;
}
