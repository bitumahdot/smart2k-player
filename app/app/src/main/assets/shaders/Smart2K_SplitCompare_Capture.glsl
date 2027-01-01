//!DESC Smart2K-SplitCompare-Capture
//!HOOK MAIN
//!BIND HOOKED
//!SAVE S2K_ORIG
//!WIDTH HOOKED.w
//!HEIGHT HOOKED.h

vec4 hook() {
    return HOOKED_tex(HOOKED_pos);
}
