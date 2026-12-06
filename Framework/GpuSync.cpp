#include "Framework/GpuSync.h"

#include "rlgl.h"

// rlgl 은 glFinish 를 감싸지 않는다. GLES·WebGL 은 GLES 3 헤더를 쓰고, 데스크톱 Windows 는 raylib 의 glad 대신
// opengl32 가 내보내는 GL 1.1 함수를 직접 선언한다(windows.h 를 넣으면 raylib 이름과 부딪친다)
#if defined(GRAPHICS_API_OPENGL_ES3)
#include <GLES3/gl3.h>
#elif defined(_WIN32)
extern "C" __declspec(dllimport) void __stdcall glFinish(void);
#elif defined(__APPLE__)
#include <OpenGL/gl3.h>
#else
#include <GL/gl.h>
#endif

namespace framework {

void FinishGpu() {
    rlDrawRenderBatchActive();
    glFinish();
}

}  // namespace framework
