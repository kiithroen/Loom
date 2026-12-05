#include "Framework/FrameSheet.h"

#include <algorithm>

namespace framework {

FrameSheet::~FrameSheet() { Clear(); }

void FrameSheet::Add(const RenderTexture2D& target, std::string label) {
    // 렌더 텍스처는 OpenGL 좌표라 위아래가 뒤집혀 있다
    Image img = LoadImageFromTexture(target.texture);
    ImageFlipVertical(&img);
    ImageResizeNN(&img, img.width * scale_, img.height * scale_);
    frames_.push_back({std::move(label), img});
}

bool FrameSheet::Export(const char* path) {
    if (frames_.empty()) {
        return false;
    }
    const int fw = frames_.front().image.width;
    const int fh = frames_.front().image.height;
    const int cols = std::min(columns_, static_cast<int>(frames_.size()));
    const int rows = (static_cast<int>(frames_.size()) + cols - 1) / cols;
    Image sheet = GenImageColor(cols * fw, rows * fh, BLACK);
    for (size_t i = 0; i < frames_.size(); ++i) {
        const int cx = static_cast<int>(i) % cols * fw;
        const int cy = static_cast<int>(i) / cols * fh;
        const char* label = frames_[i].label.c_str();
        ImageDraw(&sheet, frames_[i].image, {0, 0, static_cast<float>(fw), static_cast<float>(fh)},
                  {static_cast<float>(cx), static_cast<float>(cy), static_cast<float>(fw), static_cast<float>(fh)}, WHITE);
        ImageDrawRectangle(&sheet, cx, cy + fh - 14, MeasureText(label, 10) + 6, 14, Color{0, 0, 0, 200});
        ImageDrawText(&sheet, label, cx + 3, cy + fh - 12, 10, YELLOW);
        ImageDrawRectangleLines(&sheet, {static_cast<float>(cx), static_cast<float>(cy), static_cast<float>(fw),
                                         static_cast<float>(fh)},
                                1, DARKGRAY);
    }
    Clear();
    const bool ok = ExportImage(sheet, path);
    UnloadImage(sheet);
    return ok;
}

void FrameSheet::Clear() {
    for (Frame& frame : frames_) {
        UnloadImage(frame.image);
    }
    frames_.clear();
}

}  // namespace framework
