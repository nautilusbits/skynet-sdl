# `build android`: the debug APK, by Gradle (android/README.md). Included by
# build.cmake. JAVA_HOME names a JDK 17-23, ANDROID_HOME the SDK.
# ANDROID_VARIANT release: the release APK, for dist.

set(gradle_task assembleDebug)
if(ANDROID_VARIANT STREQUAL "release")
    set(gradle_task assembleRelease)
endif()

if(NOT DEFINED ENV{ANDROID_HOME} AND NOT DEFINED ENV{ANDROID_SDK_ROOT})
    message(FATAL_ERROR "Set ANDROID_HOME to the Android SDK (android/README.md)")
endif()
if(NOT DEFINED ENV{JAVA_HOME})
    message(FATAL_ERROR "Set JAVA_HOME to a JDK 17-23 (android/README.md)")
endif()

set(gradle_args "")
foreach(arg IN LISTS CONFIGURE_ARGS)
    # -DRETROENG_DIR=x is Gradle's -PRETROENG_DIR=x.
    string(REGEX REPLACE "^-D" "-P" arg "${arg}")
    list(APPEND gradle_args "${arg}")
endforeach()

set(gradlew sh "${ROOT}/android/gradlew")
if(CMAKE_HOST_WIN32)
    set(gradlew "${ROOT}/android/gradlew.bat")
endif()
run(${gradlew} -p "${ROOT}/android" --project-cache-dir "${OUT}/android/gradle"
    ${gradle_task} --console=plain ${gradle_args})
if(gradle_task STREQUAL "assembleDebug")
    message(STATUS "${OUT}/android/app/outputs/apk/debug/app-debug.apk")
endif()
