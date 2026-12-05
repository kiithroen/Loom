#pragma once

// 안드로이드 전용. raylib 이 android_main 에서 받은 네이티브 앱 구조체에 접근한다(수명주기 콜백, 내부 저장소 경로)
#if defined(__ANDROID__)
#include <android_native_app_glue.h>

// raylib 5.5 의 rcore_android.c 에 정의돼 있지만 raylib.h 에는 선언이 없다
extern "C" struct android_app* GetAndroidApp(void);
#endif
