// 개발 구성 여부. CMake 가 개발 구성(Debug·RelWithDebInfo)에서 LOOM_DEV 를 모든 타깃에 정의하고, 출시 구성(Release·MinSizeRel)에서는
// 정의하지 않는다. 값만 바뀌는 분기는 if constexpr (kDevBuild) 로 두 구성 모두에서 컴파일되게 쓰고, API·멤버를 없앨 때만 #ifdef LOOM_DEV 를 쓴다
#pragma once

namespace framework {

#ifdef LOOM_DEV
inline constexpr bool kDevBuild = true;
#else
inline constexpr bool kDevBuild = false;
#endif

}  // namespace framework
