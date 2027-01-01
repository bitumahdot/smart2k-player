# Keep JNI entry points for libsmart2k_core.so and mpv-android.
-keepclasseswithmembernames class com.smart2k.player.nativecore.Smart2KCoreBridge {
    native <methods>;
}
-keep class is.xyz.mpv.** { *; }
