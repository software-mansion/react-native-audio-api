# JNI reaches these by name: the system objects' natives, NativeFileInfo's static getters, and
# the JNI event payload parser's map accessors.
-keep class com.swmansion.audioapi.system.** { *; }
