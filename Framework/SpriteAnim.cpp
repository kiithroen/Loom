#include "Framework/SpriteAnim.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Framework/WorldSpace.h"
#include "Loom/Json.h"

namespace framework {

namespace {

using loom::JsonValue;

// 공용 리더에 Aseprite 사각형 읽기를 더한다. 실패하면 Error() 에 "경로: 까닭"을 남기고 false 를 돌려준다
struct Reader : loom::JsonReader {
    // {"x","y"}(withPos), {"w","h"}(withSize) 를 읽는다
    bool ReadRect(const JsonValue& obj, const char* key, const std::string& path, bool withPos, bool withSize,
                  AnimRect& out) {
        const JsonValue* v = RequireObject(obj, key, path);
        if (v == nullptr) {
            return false;
        }
        const std::string at = Child(path, key);
        AnimRect r;
        if (withPos && (!ReadInt(*v, "x", at, r.x) || !ReadInt(*v, "y", at, r.y))) {
            return false;
        }
        if (withSize && (!ReadInt(*v, "w", at, r.w) || !ReadInt(*v, "h", at, r.h))) {
            return false;
        }
        out = r;
        return true;
    }
};

bool ParseDirection(std::string_view text, AnimDirection& out) {
    if (text == "forward") {
        out = AnimDirection::Forward;
    } else if (text == "reverse") {
        out = AnimDirection::Reverse;
    } else if (text == "pingpong") {
        out = AnimDirection::PingPong;
    } else if (text == "pingpong_reverse") {
        out = AnimDirection::PingPongReverse;
    } else {
        return false;
    }
    return true;
}

// Aseprite 는 repeat 를 문자열로 쓴다("2"). 숫자도 받는다. 없으면 0(끝없음)이다
bool ReadRepeat(Reader& r, const JsonValue& tag, const std::string& path, int& out) {
    const JsonValue* v = tag.Find("repeat");
    if (v == nullptr) {
        out = 0;
        return true;
    }
    int value = -1;
    if (v->IsString()) {
        const std::string& s = v->AsString();
        if (s.empty() || s.size() > 9 || !std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; })) {
            return r.Fail(path, "repeat 가 0 이상의 정수가 아니다");
        }
        value = std::stoi(s);
    } else if (!v->GetInt(value) || value < 0) {
        return r.Fail(path, "repeat 가 0 이상의 정수가 아니다");
    }
    out = value;
    return true;
}

bool ParseFrame(Reader& r, const JsonValue& f, const std::string& path, int sheetW, int sheetH, AnimFrame& out,
                int& canvasW, int& canvasH) {
    if (!f.IsObject()) {
        return r.Fail(path, "프레임이 객체가 아니다");
    }
    if (const JsonValue* rotated = f.Find("rotated"); rotated != nullptr && rotated->AsBool()) {
        return r.Fail(path, "회전한 프레임은 읽지 않는다");
    }
    AnimRect src;
    AnimRect placed;
    AnimRect canvas;
    if (!r.ReadRect(f, "frame", path, true, true, src) || !r.ReadRect(f, "spriteSourceSize", path, true, true, placed) ||
        !r.ReadRect(f, "sourceSize", path, false, true, canvas) || !r.ReadInt(f, "duration", path, out.durationMs)) {
        return false;
    }
    if (src.w <= 0 || src.h <= 0 || src.x < 0 || src.y < 0 || src.w > sheetW - src.x || src.h > sheetH - src.y) {
        return r.Fail(path, "frame 사각형이 시트 밖으로 나간다");
    }
    if (placed.w != src.w || placed.h != src.h) {
        return r.Fail(path, "spriteSourceSize 크기가 frame 크기와 다르다");
    }
    if (placed.x < 0 || placed.y < 0 || placed.w > canvas.w - placed.x || placed.h > canvas.h - placed.y) {
        return r.Fail(path, "spriteSourceSize 가 sourceSize 캔버스 밖으로 나간다");
    }
    if (out.durationMs < 1) {
        return r.Fail(path, "duration 이 1 ms 보다 짧다");
    }
    if (canvasW == 0) {
        canvasW = canvas.w;
        canvasH = canvas.h;
    } else if (canvas.w != canvasW || canvas.h != canvasH) {
        return r.Fail(path, "sourceSize 가 앞 프레임과 다르다(Aseprite 파일 하나만 내보낸다)");
    }
    out.src = src;
    out.offsetX = placed.x;
    out.offsetY = placed.y;
    return true;
}

bool ParseTag(Reader& r, const JsonValue& t, const std::string& path, int frameCount, AnimClip& out) {
    if (!t.IsObject()) {
        return r.Fail(path, "태그가 객체가 아니다");
    }
    AnimClip clip;
    std::string direction;
    if (!r.ReadString(t, "name", path, clip.name) || !r.ReadInt(t, "from", path, clip.from) ||
        !r.ReadInt(t, "to", path, clip.to) || !r.ReadString(t, "direction", path, direction) ||
        !ReadRepeat(r, t, path, clip.repeat)) {
        return false;
    }
    if (clip.name.empty()) {
        return r.Fail(path, "태그 이름이 비었다");
    }
    if (clip.from < 0 || clip.from > clip.to || clip.to >= frameCount) {
        return r.Fail(path, "태그 '" + clip.name + "' 의 프레임 범위가 프레임 수를 벗어난다");
    }
    if (!ParseDirection(direction, clip.direction)) {
        return r.Fail(path, "태그 '" + clip.name + "' 의 방향 '" + direction + "' 을 모른다");
    }
    out = std::move(clip);
    return true;
}

// 피벗 슬라이스의 첫 키로 set 의 피벗을 정한다
bool ParsePivot(Reader& r, const JsonValue& s, const std::string& path, SpriteAnimSet& set) {
    const JsonValue* keys = s.Find("keys");
    if (keys == nullptr || !keys->IsArray() || keys->Items().empty()) {
        return r.Fail(path, "피벗 슬라이스에 keys 가 없다");
    }
    const JsonValue& key = keys->Items()[0];
    AnimRect bounds;
    AnimRect pivot;
    if (!r.ReadRect(key, "bounds", path + ".keys[0]", true, false, bounds)) {
        return false;
    }
    if (key.Find("pivot") == nullptr) {
        return r.Fail(path, "피벗 슬라이스에 pivot 이 없다(슬라이스 속성에서 피벗을 켠다)");
    }
    if (!r.ReadRect(key, "pivot", path + ".keys[0]", true, false, pivot)) {
        return false;
    }
    set.pivotX = bounds.x + pivot.x;
    set.pivotY = bounds.y + pivot.y;
    return true;
}

// 피벗이 아닌 슬라이스 하나를 판정 상자로 읽는다. 키 하나는 다음 키 앞 프레임까지 쓰고, 첫 키는 그보다 앞 프레임에도 쓴다
bool ParseBox(Reader& r, const JsonValue& s, const std::string& path, std::string name, SpriteAnimSet& set) {
    if (name.empty()) {
        return r.Fail(path, "슬라이스 이름이 비었다");
    }
    if (set.FindBox(name) >= 0) {
        return r.Fail(path, "상자 이름 '" + name + "' 이 겹친다");
    }
    const JsonValue* keys = r.RequireArray(s, "keys", path);
    if (keys == nullptr) {
        return false;
    }
    if (keys->Items().empty()) {
        return r.Fail(path, "상자 '" + name + "' 에 keys 가 없다");
    }
    const int frameCount = static_cast<int>(set.frames.size());
    AnimBox box;
    box.frames.resize(set.frames.size());
    int previous = -1;
    for (size_t k = 0; k < keys->Items().size(); ++k) {
        const JsonValue& key = keys->Items()[k];
        const std::string at = path + ".keys[" + std::to_string(k) + "]";
        int frame = 0;
        AnimRect bounds;
        if (!key.IsObject()) {
            return r.Fail(at, "키가 객체가 아니다");
        }
        if (!r.ReadInt(key, "frame", at, frame) || !r.ReadRect(key, "bounds", at, true, true, bounds)) {
            return false;
        }
        if (frame < 0 || frame >= frameCount) {
            return r.Fail(at, "frame 이 프레임 수를 벗어난다");
        }
        if (frame <= previous) {
            return r.Fail(at, "키 frame 이 커지는 순서가 아니다");
        }
        if (bounds.w < 0 || bounds.h < 0) {
            return r.Fail(at, "bounds 크기가 음수다");
        }
        // 뒤 키가 덮어쓰므로 끝까지 채운다
        for (int f = k == 0 ? 0 : frame; f < frameCount; ++f) {
            box.frames[static_cast<size_t>(f)] = bounds;
        }
        previous = frame;
    }
    box.event = set.FindEvent(name);
    box.name = std::move(name);
    set.boxes.push_back(std::move(box));
    return true;
}

// 첫 피벗 슬라이스는 피벗으로(뒤의 피벗 슬라이스는 읽지 않는다), 나머지는 판정 상자로 읽는다. 상자가 이벤트를 이으므로 이벤트를 먼저 읽는다
bool ParseSlices(Reader& r, const JsonValue& slices, SpriteAnimSet& set) {
    if (!slices.IsArray()) {
        return r.Fail("meta", "slices 가 배열이 아니다");
    }
    bool pivotSeen = false;
    for (size_t i = 0; i < slices.Items().size(); ++i) {
        const JsonValue& s = slices.Items()[i];
        const std::string path = "meta.slices[" + std::to_string(i) + "]";
        std::string name;
        if (!s.IsObject()) {
            return r.Fail(path, "슬라이스가 객체가 아니다");
        }
        if (!r.ReadString(s, "name", path, name)) {
            return false;
        }
        if (name == kPivotSliceName) {
            if (!pivotSeen && !ParsePivot(r, s, path, set)) {
                return false;
            }
            pivotSeen = true;
        } else if (!ParseBox(r, s, path, std::move(name), set)) {
            return false;
        }
    }
    return true;
}

// 셀 사용자 데이터(meta.layers[].cels[].data)를 공백·쉼표로 나눈 낱말을 그 셀 프레임의 이벤트로 더한다.
// 이름 번호는 레이어 순서, 레이어 안 셀 순서로 처음 나온 순서다
bool ParseEvents(Reader& r, const JsonValue& meta, SpriteAnimSet& set) {
    const JsonValue* layers = nullptr;
    if (!r.OptionalArray(meta, "layers", "meta", layers)) {
        return false;
    }
    if (layers == nullptr) {
        return true;
    }
    const int frameCount = static_cast<int>(set.frames.size());
    for (size_t i = 0; i < layers->Items().size(); ++i) {
        const JsonValue& layer = layers->Items()[i];
        const std::string path = "meta.layers[" + std::to_string(i) + "]";
        const JsonValue* cels = nullptr;
        if (!layer.IsObject()) {
            return r.Fail(path, "레이어가 객체가 아니다");
        }
        if (!r.OptionalArray(layer, "cels", path, cels)) {
            return false;
        }
        if (cels == nullptr) {
            continue;
        }
        for (size_t c = 0; c < cels->Items().size(); ++c) {
            const JsonValue& cel = cels->Items()[c];
            const std::string at = path + ".cels[" + std::to_string(c) + "]";
            int frame = 0;
            std::string data;
            if (!cel.IsObject()) {
                return r.Fail(at, "셀이 객체가 아니다");
            }
            if (!r.ReadInt(cel, "frame", at, frame) || !r.OptionalString(cel, "data", at, data)) {
                return false;
            }
            if (frame < 0 || frame >= frameCount) {
                return r.Fail(at, "frame 이 프레임 수를 벗어난다");
            }
            size_t start = 0;
            while (start < data.size()) {
                const size_t end = data.find_first_of(" \t\r\n,", start);
                const std::string word = data.substr(start, end == std::string::npos ? std::string::npos : end - start);
                start = end == std::string::npos ? data.size() : end + 1;
                if (word.empty()) {
                    continue;
                }
                int event = set.FindEvent(word);
                if (event < 0) {
                    if (static_cast<int>(set.events.size()) >= kMaxAnimEvents) {
                        return r.Fail(at, "이벤트 이름이 " + std::to_string(kMaxAnimEvents) + " 개를 넘는다");
                    }
                    event = static_cast<int>(set.events.size());
                    set.events.push_back(word);
                }
                set.frames[static_cast<size_t>(frame)].events |= uint64_t{1} << event;
            }
        }
    }
    return true;
}

// 한 틱에 더할 시간(1000 ms × 배속). 배속은 0 ~ 1000 으로 자른다
int TimePerTick(float speed) {
    if (!(speed > 0.0f)) {
        return 0;
    }
    return static_cast<int>(std::lround(std::min(speed, 1000.0f) * 1000.0f));
}

bool IsPingPong(AnimDirection d) { return d == AnimDirection::PingPong || d == AnimDirection::PingPongReverse; }

}  // namespace

int SpriteAnimSet::FindClip(std::string_view name) const {
    for (size_t i = 0; i < clips.size(); ++i) {
        if (clips[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int SpriteAnimSet::FindEvent(std::string_view name) const {
    for (size_t i = 0; i < events.size(); ++i) {
        if (events[i] == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int SpriteAnimSet::FindBox(std::string_view name) const {
    for (size_t i = 0; i < boxes.size(); ++i) {
        if (boxes[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool ParseAsepriteSheet(std::string_view json, SpriteAnimSet& out, std::string& error) {
    JsonValue root;
    if (!loom::ParseJson(json, root, error)) {
        return false;
    }
    if (!root.IsObject()) {
        error = "최상위가 객체가 아니다";
        return false;
    }
    Reader r;
    SpriteAnimSet set;
    const JsonValue* meta = r.RequireObject(root, "meta", "");
    AnimRect size;
    if (meta == nullptr || !r.ReadRect(*meta, "size", "meta", false, true, size)) {
        error = r.Error();
        return false;
    }
    set.sheetWidth = size.w;
    set.sheetHeight = size.h;
    if (!r.OptionalString(*meta, "image", "meta", set.image)) {
        error = r.Error();
        return false;
    }
    // 플랫폼과 상관없이 같은 판정을 하려고 직접 본다: 슬래시·역슬래시로 시작하거나 드라이브 문자("C:")가 붙은 경로
    const std::string& image = set.image;
    if (!image.empty() && (image[0] == '/' || image[0] == '\\' || (image.size() >= 2 && image[1] == ':'))) {
        error = "meta: image 가 절대 경로다(JSON 옆 상대 경로로 내보낸다)";
        return false;
    }

    const JsonValue* frames = r.Require(root, "frames", "");
    if (frames == nullptr) {
        error = r.Error();
        return false;
    }
    // json-hash 는 멤버 순서, json-array 는 원소 순서가 프레임 순서다
    std::vector<const JsonValue*> frameValues;
    if (frames->IsObject()) {
        for (const JsonValue::Member& m : frames->Members()) {
            frameValues.push_back(&m.second);
        }
    } else if (frames->IsArray()) {
        for (const JsonValue& v : frames->Items()) {
            frameValues.push_back(&v);
        }
    } else {
        error = "frames 가 객체나 배열이 아니다";
        return false;
    }
    if (frameValues.empty()) {
        error = "frames 가 비었다";
        return false;
    }
    set.frames.resize(frameValues.size());
    for (size_t i = 0; i < frameValues.size(); ++i) {
        if (!ParseFrame(r, *frameValues[i], "frames[" + std::to_string(i) + "]", set.sheetWidth, set.sheetHeight,
                        set.frames[i], set.canvasWidth, set.canvasHeight)) {
            error = r.Error();
            return false;
        }
    }

    const JsonValue* tags = nullptr;
    if (!r.OptionalArray(*meta, "frameTags", "meta", tags)) {
        error = r.Error();
        return false;
    }
    if (tags != nullptr) {
        for (size_t i = 0; i < tags->Items().size(); ++i) {
            const std::string path = "meta.frameTags[" + std::to_string(i) + "]";
            AnimClip clip;
            if (!ParseTag(r, tags->Items()[i], path, static_cast<int>(set.frames.size()), clip)) {
                error = r.Error();
                return false;
            }
            if (set.FindClip(clip.name) >= 0) {
                error = path + ": 태그 이름 '" + clip.name + "' 이 겹친다";
                return false;
            }
            set.clips.push_back(std::move(clip));
        }
    }

    if (!ParseEvents(r, *meta, set)) {
        error = r.Error();
        return false;
    }
    set.pivotX = set.canvasWidth / 2;
    set.pivotY = set.canvasHeight / 2;
    if (const JsonValue* slices = meta->Find("slices"); slices != nullptr && !ParseSlices(r, *slices, set)) {
        error = r.Error();
        return false;
    }
    out = std::move(set);
    return true;
}

AnimRect AnimFrameDest(const SpriteAnimSet& set, int frame, int x, int y, bool flipX, bool flipY) {
    if (frame < 0 || frame >= static_cast<int>(set.frames.size())) {
        return {};
    }
    const AnimFrame& f = set.frames[static_cast<size_t>(frame)];
    // 뒤집으면 캔버스 좌표 c 가 피벗을 지나는 축에 비친 자리(pivot - (c - pivot))로 간다
    const int left = flipX ? x + set.pivotX - f.offsetX - f.src.w : x - set.pivotX + f.offsetX;
    const int top = flipY ? y + set.pivotY - f.offsetY - f.src.h : y - set.pivotY + f.offsetY;
    return {left, top, f.src.w, f.src.h};
}

bool AnimBoxAt(const SpriteAnimSet& set, int box, int frame, bool flipX, bool flipY, AnimRect& out) {
    if (box < 0 || box >= static_cast<int>(set.boxes.size()) || frame < 0 || frame >= static_cast<int>(set.frames.size())) {
        return false;
    }
    const AnimBox& b = set.boxes[static_cast<size_t>(box)];
    if (b.event < 0 || b.event >= kMaxAnimEvents || frame >= static_cast<int>(b.frames.size()) ||
        (set.frames[static_cast<size_t>(frame)].events & (uint64_t{1} << b.event)) == 0) {
        return false;
    }
    const AnimRect& r = b.frames[static_cast<size_t>(frame)];
    if (r.w <= 0 || r.h <= 0) {
        return false;
    }
    // AnimFrameDest 와 같은 축: 뒤집으면 피벗 기준 오른쪽 끝(c - pivot)이 -(c - pivot) 로 와서 왼쪽 끝이 된다
    const int left = flipX ? set.pivotX - (r.x + r.w) : r.x - set.pivotX;
    const int top = flipY ? set.pivotY - (r.y + r.h) : r.y - set.pivotY;
    out = {left, top, r.w, r.h};
    return true;
}

void SpriteAnimator::Bind(const SpriteAnimSet* set) {
    // 옛 세트는 아직 살아 있어야 한다(계약). 이름을 먼저 떠 둔다
    const std::string name(Current());
    const AnimPlayOptions options = options_;
    set_ = set;
    clip_ = -1;
    frame_ = -1;
    queued_ = -1;
    elapsed_ = 0;
    playing_ = false;
    finished_ = false;
    fresh_ = false;
    if (set_ != nullptr && !name.empty()) {
        if (const int clip = set_->FindClip(name); clip >= 0) {
            Start(clip, options);
        }
    }
}

bool SpriteAnimator::Play(std::string_view name, const AnimPlayOptions& options) {
    if (set_ == nullptr) {
        return false;
    }
    const int clip = set_->FindClip(name);
    if (clip < 0) {
        return false;
    }
    queued_ = -1;
    if (clip == clip_ && !options.restart && !finished_) {
        // 도는 중이면 그대로, 멈춤·정지면 이어서 튼다
        playing_ = true;
        return true;
    }
    Start(clip, options);
    return true;
}

bool SpriteAnimator::PlayInPhase(std::string_view name, const AnimPlayOptions& options) {
    if (set_ == nullptr) {
        return false;
    }
    const int clip = set_->FindClip(name);
    if (clip < 0) {
        return false;
    }
    if (clip == clip_ || clip_ < 0 || clip_ >= static_cast<int>(set_->clips.size()) || finished_) {
        return Play(name, options);
    }
    const AnimClip& from = set_->clips[static_cast<size_t>(clip_)];
    const AnimClip& to = set_->clips[static_cast<size_t>(clip)];
    if (to.to - to.from != from.to - from.from || to.direction != from.direction) {
        return Play(name, options);
    }
    // 같은 길이·방향이라 step_·legsLeft_ 가 새 태그에서도 그대로 뜻이 통한다. elapsed_ 가 새 프레임 길이를 넘으면 다음 Step 이 넘긴다
    frame_ = to.from + (frame_ - from.from);
    clip_ = clip;
    queued_ = -1;
    playing_ = true;
    return true;
}

bool SpriteAnimator::Queue(std::string_view name, const AnimPlayOptions& options) {
    if (set_ == nullptr) {
        return false;
    }
    const int clip = set_->FindClip(name);
    if (clip < 0) {
        return false;
    }
    if (!playing_) {
        queued_ = -1;
        Start(clip, options);
        return true;
    }
    queued_ = clip;
    queuedOptions_ = options;
    return true;
}

void SpriteAnimator::Pause() { playing_ = false; }

void SpriteAnimator::Stop() {
    queued_ = -1;
    if (set_ != nullptr && clip_ >= 0) {
        Start(clip_, options_);
    }
    playing_ = false;
}

void SpriteAnimator::SetSpeed(float speed) {
    speed_ = speed > 0.0f ? std::min(speed, 1000.0f) : 0.0f;
    perTick_ = TimePerTick(speed_);
    options_.speed = speed_;
}

void SpriteAnimator::Start(int clip, const AnimPlayOptions& options) {
    const AnimClip& c = set_->clips[static_cast<size_t>(clip)];
    const bool reverse = c.direction == AnimDirection::Reverse || c.direction == AnimDirection::PingPongReverse;
    clip_ = clip;
    step_ = reverse ? -1 : 1;
    frame_ = reverse ? c.to : c.from;
    switch (options.loop) {
        case AnimLoop::Loop: legsLeft_ = -1; break;
        case AnimLoop::Once: legsLeft_ = IsPingPong(c.direction) ? 2 : 1; break;
        case AnimLoop::Default: legsLeft_ = c.repeat == 0 ? -1 : c.repeat; break;
    }
    options_ = options;
    SetSpeed(options.speed);
    elapsed_ = 0;
    playing_ = true;
    finished_ = false;
    fresh_ = true;
}

bool SpriteAnimator::Advance() {
    const AnimClip& c = set_->clips[static_cast<size_t>(clip_)];
    int next = frame_ + step_;
    if (next < c.from || next > c.to) {
        // 구간 하나를 다 돌았다
        if (legsLeft_ > 0) {
            --legsLeft_;
        }
        if (legsLeft_ == 0) {
            return false;
        }
        if (IsPingPong(c.direction)) {
            // 끝 프레임을 한 번만 보이고 꺾는다. 프레임이 하나면 제자리다
            step_ = -step_;
            next = std::clamp(frame_ + step_, c.from, c.to);
        } else {
            next = step_ > 0 ? c.from : c.to;
        }
        justLooped_ = true;
    }
    if (next != frame_) {
        frameChanged_ = true;
    }
    frame_ = next;
    Enter();
    return true;
}

void SpriteAnimator::Enter() { enteredEvents_ |= FrameEvents(); }

uint64_t SpriteAnimator::FrameEvents() const {
    if (set_ == nullptr || frame_ < 0 || frame_ >= static_cast<int>(set_->frames.size())) {
        return 0;
    }
    return set_->frames[static_cast<size_t>(frame_)].events;
}

bool SpriteAnimator::HasEvent(int event) const {
    return event >= 0 && event < kMaxAnimEvents && (FrameEvents() & (uint64_t{1} << event)) != 0;
}

bool SpriteAnimator::JustEntered(int event) const {
    return event >= 0 && event < kMaxAnimEvents && (enteredEvents_ & (uint64_t{1} << event)) != 0;
}

void SpriteAnimator::Step(int ticks) {
    justFinished_ = false;
    justLooped_ = false;
    frameChanged_ = false;
    enteredEvents_ = 0;
    if (!playing_ || set_ == nullptr || ticks <= 0) {
        return;
    }
    if (clip_ < 0 || clip_ >= static_cast<int>(set_->clips.size()) || frame_ < 0 ||
        frame_ >= static_cast<int>(set_->frames.size())) {
        // 세트가 재생기 모르게 바뀌었다(계약 위반). 멈춘다
        playing_ = false;
        return;
    }
    // 막 시작한 태그는 이번 Step 의 첫 틱을 시작 틱으로 쳐서 시간을 더하지 않는다
    int64_t ticksToAdd = ticks;
    if (fresh_) {
        fresh_ = false;
        --ticksToAdd;
        Enter();
    }
    elapsed_ += static_cast<int64_t>(perTick_) * ticksToAdd;
    while (playing_) {
        const int64_t length = static_cast<int64_t>(set_->frames[static_cast<size_t>(frame_)].durationMs) * kTickRate;
        if (length <= 0) {
            playing_ = false;
            break;
        }
        if (elapsed_ < length) {
            break;
        }
        elapsed_ -= length;
        if (Advance()) {
            continue;
        }
        justFinished_ = true;
        if (queued_ >= 0) {
            // 남은 시간을 대기열 태그의 배속 기준으로 환산해 이어 쓴다
            const int64_t carry = elapsed_;
            const int oldPerTick = perTick_;
            const int next = queued_;
            const int previousFrame = frame_;
            queued_ = -1;
            Start(next, queuedOptions_);
            fresh_ = false;
            elapsed_ = oldPerTick > 0 ? (carry * perTick_) / oldPerTick : 0;
            if (frame_ != previousFrame) {
                frameChanged_ = true;
            }
            Enter();
            continue;
        }
        playing_ = false;
        finished_ = true;
        elapsed_ = 0;
    }
}

std::string_view SpriteAnimator::Current() const {
    if (set_ == nullptr || clip_ < 0 || clip_ >= static_cast<int>(set_->clips.size())) {
        return {};
    }
    return set_->clips[static_cast<size_t>(clip_)].name;
}

int SpriteAnimator::ClipFrame() const {
    if (set_ == nullptr || clip_ < 0 || clip_ >= static_cast<int>(set_->clips.size()) || frame_ < 0) {
        return -1;
    }
    return frame_ - set_->clips[static_cast<size_t>(clip_)].from;
}

}  // namespace framework
