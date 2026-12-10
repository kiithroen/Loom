#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace framework {

// Aseprite 스프라이트 시트 애니메이션. Aseprite 가 내보낸 시트 JSON(--format json-hash 또는 json-array, --list-tags,
// --list-slices, --list-layers)을 읽은 세트(SpriteAnimSet)와, 세트의 태그를 이름으로 재생하는 값 타입 재생기(SpriteAnimator)다.
// 프레임 이벤트(셀 사용자 데이터)와 판정 상자(피벗 밖 슬라이스)도 읽는다.
// raylib 없이 돌아 시뮬레이션·헤드리스 테스트에서 쓴다. 시트 PNG 를 읽고 그리는 일은 Framework/SpriteAnimDraw.h 가 한다

// 정수 픽셀 사각형(왼쪽 위와 크기)
struct AnimRect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};

// Aseprite 프레임 하나. src 는 시트 안의 사각형, offsetX·offsetY 는 원래 캔버스 안에서 src 의 왼쪽 위(spriteSourceSize)다.
// 트림하지 않고 내보내면 오프셋은 0 이고 src 크기가 캔버스 크기다. events 는 이 프레임의 이벤트 묶음(비트 i 가 SpriteAnimSet::events[i])이다
struct AnimFrame {
    AnimRect src;
    int offsetX = 0;
    int offsetY = 0;
    int durationMs = 0;
    uint64_t events = 0;
};

// 시트 하나가 가질 수 있는 이벤트 이름 수(AnimFrame::events 의 비트 수)
inline constexpr int kMaxAnimEvents = 64;

// 피벗 슬라이스가 아닌 슬라이스 하나를 읽은 판정 상자. frames[i] 는 프레임 i 의 캔버스 안 사각형이고, 크기가 0 이면 그 프레임에는 상자가 없다.
// 프레임 i 의 사각형은 i 이하에서 가장 늦은 키의 bounds 이고, 첫 키보다 앞 프레임은 첫 키를 쓴다(Aseprite 와 같다).
// event 는 이름이 같은 이벤트의 번호(없으면 -1)이고, 상자는 그 이벤트가 있는 프레임에서만 켜진다(AnimBoxAt)
struct AnimBox {
    std::string name;
    std::vector<AnimRect> frames;
    int event = -1;
};

// 태그의 재생 방향. 핑퐁은 끝 프레임을 두 번 보여 주지 않고 꺾는다(Aseprite 와 같다)
enum class AnimDirection : uint8_t { Forward, Reverse, PingPong, PingPongReverse };

// Aseprite 태그 하나. from·to 는 세트 프레임 번호(양 끝 포함)다.
// repeat 는 한 방향 통과(구간)를 몇 번 할지이고 0 이면 끝없이 돈다. 핑퐁은 가는 길과 오는 길을 하나씩 센다
struct AnimClip {
    std::string name;
    int from = 0;
    int to = 0;
    AnimDirection direction = AnimDirection::Forward;
    int repeat = 0;
};

// Aseprite 파일 하나를 내보낸 시트. 모든 프레임의 원래 캔버스 크기가 같다.
// pivotX·pivotY 는 그릴 때 위치에 맞출 캔버스 안의 점(픽셀 모서리 좌표)이다: 이름이 kPivotSliceName 인 슬라이스의
// 첫 키에서 bounds 왼쪽 위 + pivot 이고, 그 슬라이스가 없으면 캔버스 가운데(홀수 크기는 내림)다
struct SpriteAnimSet {
    std::string image;  // meta.image: JSON 이 있는 폴더 기준 시트 PNG 경로
    int sheetWidth = 0;
    int sheetHeight = 0;
    int canvasWidth = 0;
    int canvasHeight = 0;
    int pivotX = 0;
    int pivotY = 0;
    std::vector<AnimFrame> frames;
    std::vector<AnimClip> clips;
    std::vector<std::string> events;  // 프레임 이벤트 이름. 레이어 순서, 레이어 안 셀 순서로 처음 나온 순서다
    std::vector<AnimBox> boxes;       // 판정 상자. 슬라이스 순서다

    // name 인 태그·이벤트·상자의 번호. 없으면 -1
    int FindClip(std::string_view name) const;
    int FindEvent(std::string_view name) const;
    int FindBox(std::string_view name) const;
};

inline constexpr std::string_view kPivotSliceName = "pivot";

// Aseprite 시트 JSON 을 읽는다. frames 는 객체(json-hash, 멤버 순서가 프레임 순서)나 배열(json-array)이다.
// 프레임 이벤트는 셀 사용자 데이터(meta.layers[].cels[].data)를 공백·쉼표로 나눈 낱말이고, 레이어는 가리지 않는다.
// 판정 상자는 이름이 kPivotSliceName 이 아닌 슬라이스다.
// 회전한 프레임, 시트 밖으로 나가는 사각형, 1 ms 미만 길이, 프레임마다 다른 캔버스 크기, 범위를 벗어나거나 이름이 겹치는 태그,
// 모르는 방향, 피벗이 없는 피벗 슬라이스, 절대 경로 image, 프레임 범위를 벗어난 셀, kMaxAnimEvents 개를 넘는 이벤트 이름,
// 이름이 비거나 겹치는 상자, 키가 없거나 키 프레임이 범위를 벗어나거나 커지는 순서가 아닌 상자, 음수 크기 bounds 는 실패한다.
// 실패하면 error 에 JSON 오류("줄:칸: 까닭")나 "frames[3]: 까닭" 꼴의 위치와 까닭을 넣고 out 은 그대로 둔다
bool ParseAsepriteSheet(std::string_view json, SpriteAnimSet& out, std::string& error);

// frame 을 그릴 화면 사각형. (x, y) 는 피벗이 올 화면 픽셀 위치다. flipX·flipY 면 그림을 피벗을 지나는 축으로 뒤집은 자리다
// (그릴 때 src 도 같은 축으로 뒤집는다). frame 이 범위 밖이면 크기 0 사각형이다
AnimRect AnimFrameDest(const SpriteAnimSet& set, int frame, int x, int y, bool flipX, bool flipY);

// box 상자가 frame 에서 켜져 있으면(그 프레임에 이름이 같은 이벤트가 있고 사각형 크기가 0 이 아니면) out 에 피벗을 (0, 0) 으로 둔
// 사각형을 넣고 true 다. flipX·flipY 면 피벗을 지나는 축으로 뒤집은 자리다(AnimFrameDest 와 같은 축).
// 번호가 범위 밖이거나 꺼져 있으면 false 이고 out 은 그대로다
bool AnimBoxAt(const SpriteAnimSet& set, int box, int frame, bool flipX, bool flipY, AnimRect& out);

// 재생 길이 규칙. Default 는 태그의 repeat 를 따르고, Loop 는 끝없이, Once 는 한 바퀴(핑퐁은 갔다 오기)만 돈다
enum class AnimLoop : uint8_t { Default, Loop, Once };

struct AnimPlayOptions {
    AnimLoop loop = AnimLoop::Default;
    float speed = 1.0f;    // 재생 배속. 음수는 0 으로 본다
    bool restart = false;  // 같은 태그가 이미 돌고 있어도 처음부터 다시 튼다
};

// 세트의 태그를 이름으로 재생하는 값 타입 재생기. 엔티티 구조체에 그대로 넣고 고정 틱마다 Step 을 부른다.
// 시간은 정수(프레임 길이 ms × 틱 레이트)로 재서 틱 레이트와 맞지 않는 길이도 누적 오차 없이 같은 틱에 넘어간다.
// Play·Queue·Bind 로 시작한 태그는 그 뒤 첫 Step 의 첫 틱에 시간을 더하지 않는다: 한 틱 안에서 로직(Play) 다음 Step 을 부르면
// 첫 프레임도 제 길이만큼 보인다.
// 세트는 가리키기만 하므로 재생기보다 오래 살아야 한다. 세트를 다시 읽으면 새 세트를 만든 뒤 Bind 하고 옛 세트를 버린다
class SpriteAnimator {
public:
    SpriteAnimator() = default;
    explicit SpriteAnimator(const SpriteAnimSet* set) : set_(set) {}

    // 세트를 바꾼다. 지금 태그와 이름이 같은 태그가 새 세트에 있으면 그 태그를 처음부터, 없으면 멈추고 비운다. 대기열은 비운다
    void Bind(const SpriteAnimSet* set);
    const SpriteAnimSet* Set() const { return set_; }

    // name 태그를 튼다. 같은 태그가 돌고 있으면 그대로 두고(restart 면 처음부터), Pause·Stop 한 자리면 거기서 이어서,
    // 끝난 태그면 처음부터 튼다. 같은 태그를 이어서 틀 때는 options 를 쓰지 않는다(배속은 SetSpeed).
    // 대기열은 비운다. 세트가 없거나 모르는 이름이면 false 이고 아무것도 바꾸지 않는다
    bool Play(std::string_view name, const AnimPlayOptions& options = {});
    // name 태그를 지금 태그의 위상에 이어 튼다. 지금 태그가 끝나지 않았고 name 이 프레임 수와 방향이 같은 다른 태그면, 태그 안 프레임 위치·
    // 프레임 안 경과 시간·진행 쪽·남은 구간 수·배속·처음 시작 여부를 그대로 둔 채 태그만 바꾸고 재생한다(지금 프레임에 다시 들어서지 않는다).
    // 대기열은 비운다. 그 밖에는 Play(name, options) 와 같다. 달리기와 달리며 쏘기처럼 주기가 같은 변형 태그를 오갈 때 쓴다
    bool PlayInPhase(std::string_view name, const AnimPlayOptions& options = {});
    // 지금 태그가 끝나면 이어서 틀 태그 하나를 둔다(다시 부르면 바꾼다). 끝없이 도는 태그 뒤에서는 틀지 않는다.
    // 재생 중이 아니면(멈춤·정지·끝남 포함) 바로 튼다. 모르는 이름이면 false 다
    bool Queue(std::string_view name, const AnimPlayOptions& options = {});
    void ClearQueue() { queued_ = -1; }
    // 지금 프레임에서 멈춘다. Play 로 같은 태그를 부르면 이어서 돈다
    void Pause();
    // 멈추고 태그의 첫 프레임으로 돌아가며 대기열을 비운다
    void Stop();
    void SetSpeed(float speed);

    // 고정 틱 ticks 개만큼 진행한다. 길이가 남은 채로 태그가 끝나면 대기열 태그가 남은 시간을 이어서 쓴다
    void Step(int ticks = 1);

    // 지금 태그 이름. 없으면 빈 문자열
    std::string_view Current() const;
    bool IsPlaying() const { return playing_; }
    // 끝이 있는 태그가 마지막 프레임에 닿아 멈췄는지
    bool IsFinished() const { return finished_; }
    // 지난 Step 동안 태그가 끝났는지(대기열 태그로 넘어갔어도 true), 구간을 넘어 다시 돌았는지, 프레임이 바뀌었는지
    bool JustFinished() const { return justFinished_; }
    bool JustLooped() const { return justLooped_; }
    bool FrameChanged() const { return frameChanged_; }
    // 그릴 세트 프레임 번호. 태그가 없으면 -1
    int Frame() const { return frame_; }
    // 태그 안 위치(Frame - from). 태그가 없으면 -1
    int ClipFrame() const;
    float Speed() const { return speed_; }

    // 지금 프레임의 이벤트 묶음(비트 i 가 세트의 events[i]). 태그가 없으면 0
    uint64_t FrameEvents() const;
    // 지난 Step 동안 들어선 프레임들의 이벤트 묶음. 그 Step 에서 넘어간 프레임 모두(틱보다 짧아 그려지지 않고 지나간 프레임,
    // 다시 돌아 같은 프레임에 들어선 것 포함)와, 태그를 처음부터 시작한 뒤(Play·Queue·Bind, Stop 뒤 Play) 첫 Step 의 첫 프레임이 든다.
    // 멈춤 뒤 이어서 틀 때는 지금 프레임에 다시 들어서지 않는다
    uint64_t EnteredEvents() const { return enteredEvents_; }
    // 지금 프레임에 event 번호 이벤트가 있는지, 지난 Step 에 들어선 프레임에 있었는지. 범위 밖 번호(-1 포함)면 false
    bool HasEvent(int event) const;
    bool JustEntered(int event) const;

private:
    void Start(int clip, const AnimPlayOptions& options);
    // 지금 프레임 길이를 다 썼을 때 다음 프레임으로 넘긴다. 태그가 끝나면 false
    bool Advance();
    // 지금 프레임에 들어섰다고 적는다(EnteredEvents)
    void Enter();

    const SpriteAnimSet* set_ = nullptr;
    int clip_ = -1;
    int frame_ = -1;
    int step_ = 1;            // 지금 구간에서 프레임이 움직이는 쪽(+1, -1)
    int legsLeft_ = -1;       // 남은 구간 수. -1 이면 끝없다
    int64_t elapsed_ = 0;     // 지금 프레임에서 지난 시간(ms × 틱 레이트)
    int perTick_ = 1000;      // 한 틱에 더할 시간(1000 ms × 배속)
    float speed_ = 1.0f;
    AnimPlayOptions options_{};  // 지금 태그를 튼 옵션(Stop·Bind 가 다시 시작할 때 쓴다)
    int queued_ = -1;
    AnimPlayOptions queuedOptions_{};
    bool playing_ = false;
    bool finished_ = false;
    bool fresh_ = false;  // 막 시작해 다음 Step 의 첫 틱을 시작 틱으로 칠지
    bool justFinished_ = false;
    bool justLooped_ = false;
    bool frameChanged_ = false;
    uint64_t enteredEvents_ = 0;
};

}  // namespace framework
