#pragma once

namespace framework {

// raylib 이 모아 둔 그리기를 보내고, GPU 가 그때까지 받은 명령을 다 끝낼 때까지 기다린다(glFinish).
// 프로파일러의 GPU 동기 측정이 구역 시간에 그 단계의 GPU 시간을 넣으려고 쓴다. CPU 와 GPU 가 겹쳐 돌지 못하게 되므로
// 측정할 때만 부른다. 메인 스레드(GL 컨텍스트)에서만 쓴다
void FinishGpu();

}  // namespace framework
