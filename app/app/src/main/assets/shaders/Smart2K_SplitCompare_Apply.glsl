//!DESC Smart2K-SplitCompare-Apply
//!HOOK MAIN
//!BIND HOOKED
//!BIND S2K_ORIG

vec4 hook() {
    float x = HOOKED_pos.x;
    // Crisp white/indigo center divider line separating Enhanced (LEFT) and Original (RIGHT)
    if (abs(x - 0.5) < 0.0018) {
        return vec4(0.49, 0.61, 1.0, 1.0);
    }
    if (x > 0.5) {
        return S2K_ORIG_tex(HOOKED_pos);
    }
    return HOOKED_tex(HOOKED_pos);
}
