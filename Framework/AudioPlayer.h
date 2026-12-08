#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "raylib.h"

namespace framework {

// 미리 합성한 효과음(raylib Sound), 루프 BGM, 루프 효과음(트랙·칸마다 메모리 WAV 의 raylib Music)을 재생한다.
// 효과음·BGM·루프 효과음은 게임이 정한 정수 번호로 부른다. 오디오 장치가 없으면 모든 호출이 아무 일도 하지 않는다.
// 음량·음소거는 공통 옵션(Framework/Options.h)이 마스터 볼륨으로 정한다
class AudioPlayer {
public:
    static constexpr int kNoBgm = -1;
    static constexpr int kNoLoop = -1;

    AudioPlayer() = default;
    ~AudioPlayer();

    // raylib Sound·Music 핸들을 소유하므로 복사하면 이중 해제된다
    AudioPlayer(const AudioPlayer&) = delete;
    AudioPlayer& operator=(const AudioPlayer&) = delete;

    // 오디오 장치가 준비됐으면 true 를 돌려준다. false 면 음원을 합성할 필요가 없다
    bool Init();
    void Shutdown();

    // id 번 효과음 칸에 -1~1 실수 샘플을 gain 을 곱한 PCM16 Sound 로 올린다. 빈 샘플이면 칸을 비워 둔다
    void LoadSfx(int id, const std::vector<float>& samples, float gain);
    // track 번 BGM 칸에 PCM16 루프(synth::kSampleRate 모노)를 넣는다. 지금 트랙을 바꿔 넣으면 처음부터 다시 튼다
    void LoadBgm(int track, const std::vector<int16_t>& pcm);
    // id 번 루프 효과음 칸에 -1~1 실수 샘플을 gain 을 곱해 넣는다. 끝에서 처음으로 이어 붙여 되풀이하므로 끝과 처음이 이어지게 만든다.
    // 지금 트는 칸을 바꿔 넣으면 처음부터 다시 튼다
    void LoadLoop(int id, const std::vector<float>& samples, float gain);

    void PlaySfx(int id);
    // 다른 트랙으로 바꾸면 처음부터 튼다. kNoBgm 이면 멈춘다
    void SetBgm(int track);
    // 루프 효과음은 한 번에 하나만 튼다. 다른 칸으로 바꾸면 처음부터 틀고, kNoLoop 면 멈춘다. 같은 칸이면 이어서 튼다
    void SetLoop(int id);
    // BGM 과 루프 효과음을 함께 멈추거나 이어서 튼다. 이미 튼 효과음(Sound)은 끝까지 난다
    void SetPaused(bool paused);

    int CurrentBgm() const { return bgm_.current; }
    int CurrentLoop() const { return loop_.current; }

    // 매 틱 불러 재생 중인 BGM·루프 효과음의 스트림 버퍼를 채운다
    void Update();

private:
    // 한 칸: raylib Music 과 그것이 읽는 WAV 바이트. Music 은 바이트를 복사하지 않고 가리키므로 함께 살아야 한다
    // (vector 를 옮겨도 바이트 버퍼 자리는 그대로다)
    struct StreamSlot {
        std::vector<uint8_t> wav;
        Music music{};
        bool loaded = false;
    };

    // 한 번에 한 칸만 되풀이해 트는 스트림 채널(BGM, 루프 효과음)
    struct Channel {
        std::vector<StreamSlot> slots;
        int current = -1;
        bool started = false;  // 지금 칸을 처음부터 틀었는지(그 뒤의 일시정지는 이어서 튼다)
        bool playing = false;
    };

    static bool ValidSlot(const Channel& channel, int id);
    void LoadStream(Channel& channel, int id, const std::vector<int16_t>& pcm);
    void SelectStream(Channel& channel, int id);
    void UnloadSlot(StreamSlot& slot);
    void UnloadChannel(Channel& channel);
    void RefreshChannel(Channel& channel);
    void UpdateChannel(Channel& channel);

    std::vector<Sound> sfx_;
    Channel bgm_;
    Channel loop_;

    bool initialized_ = false;
    bool paused_ = false;
};

}  // namespace framework
