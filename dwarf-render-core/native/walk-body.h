enum { WALK_RIGHT_HELD=1, WALK_LEFT_HELD=2, WALK_BOTH_HELD=3 };
static const double walk_lean_radians=2.6*0.017453292519943295;
static const double walk_weight_shift=0.022;

static double walk_arm_scale(unsigned held,unsigned arm) {
    return held&arm ? .5 : 1;
}

/* Positive phase is the right foot forward and the left shoulder leading. */
static double walk_body_drive(double stride,unsigned held) {
    unsigned leading=stride>=0 ? WALK_LEFT_HELD:WALK_RIGHT_HELD;
    return stride*(held&leading ? .58 : 1);
}
