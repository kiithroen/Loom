#pragma once

#include <string>
#include <vector>

#include "raylib.h"

namespace framework {

// 화면 확인용 캡처 도구가 쓰는 프레임 시트(데스크톱 전용). 렌더 텍스처의 지금 내용을 라벨과 함께 한 칸씩 모아
// 격자 한 장의 PNG 로 저장한다. 모든 칸은 처음 더한 프레임과 크기가 같다고 본다
class FrameSheet {
public:
    // columns: 한 줄에 놓을 칸 수, scale: 칸마다 가상 해상도를 키우는 정수 배율
    FrameSheet(int columns, int scale) : columns_(std::max(1, columns)), scale_(std::max(1, scale)) {}
    ~FrameSheet();

    FrameSheet(const FrameSheet&) = delete;
    FrameSheet& operator=(const FrameSheet&) = delete;

    void Add(const RenderTexture2D& target, std::string label);
    // 모은 칸이 없거나 저장에 실패하면 false 다. 저장한 뒤 모은 칸을 비운다
    bool Export(const char* path);

private:
    struct Frame {
        std::string label;
        Image image{};
    };

    void Clear();

    int columns_;
    int scale_;
    std::vector<Frame> frames_;
};

}  // namespace framework
