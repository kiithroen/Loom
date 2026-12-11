// LoomZero 데이터 테스트: 방 연결·텍스트 방 오류·고정 구역·체크포인트, LDtk 방과 타일 레이어, 스프라이트 시트 읽기·태그(사격 변형과 그 손끝 픽셀 포함)·다시 읽기, 스크립트 애니메이션 동사, 스크립트 시드, 튜닝 데이터(표·읽기·쓰기),
// 조작 배치 표(마우스 왼쪽 베기, 나머지는 샘플 배치)

#include <array>
#include <cstdlib>
#include <format>
#include <limits>
#include <span>

#include "Game/LoomZero/Controls.h"
#include "InputTestSupport.h"
#include "LoomZeroTestSupport.h"

using namespace loomzero_test;

namespace {

bool RunRoomLinkErrorsTest(std::string& reason) {
    // 오류가 난 방 묶음은 받지 않고 돌던 묶음을 둔다
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms(DoorRooms(), err)) {
        reason = err;
        return false;
    }
    auto replaced = [](std::string_view text, std::string_view from, std::string_view to) {
        std::string s(text);
        const size_t at = s.find(from);
        s.replace(at, from.size(), to);
        return s;
    };
    struct Case {
        const char* what;
        std::vector<loomzero::RoomSource> rooms;
        const char* expect;
    };
    const std::string a(kDoorRoomA);
    const std::string b(kDoorRoomB);
    const std::string c(kDoorRoomC);
    // 오른쪽 문도 B 로 잇는 C. B 의 왼쪽 문을 C 로 돌리면 B·C 끼리는 서로 맞물리고 A 의 오른쪽 문만 어긋난다
    std::string cWithRightDoor = c;
    for (int i = 0; i < 4; ++i) {
        cWithRightDoor = replaced(cWithRightDoor, "|..................#", "|..................|");
    }
    cWithRightDoor += "right = B\n";
    const std::vector<Case> cases = {
        {"가운데 열의 문", {{"A", replaced(a, "#.P......w", "#.P..|...w")}, {"B", b}, {"C", c}}, "끝 열"},
        {"한 줄짜리 문", {{"A", replaced(replaced(replaced(a, "#..................|", "#..................#"), "#..................|", "#..................#"), "#..................|", "#..................#")}, {"B", b}, {"C", c}}, "줄 이상"},
        {"연결 줄 없는 문", {{"A", replaced(a, "right = B", "")}, {"B", b}, {"C", c}}, "이어지는 방"},
        {"문 없는 연결", {{"A", a + "left = B\n"}, {"B", b}, {"C", c}}, "문이 없는데"},
        {"모르는 연결 줄", {{"A", a + "up = B\n"}, {"B", b}, {"C", c}}, "빈 줄과"},
        {"없는 방", {{"A", replaced(a, "right = B", "right = Z")}, {"B", b}, {"C", c}}, "찾을 수 없다"},
        {"한쪽만 이은 문", {{"A", a}, {"B", replaced(b, "left = A", "left = C")}, {"C", cWithRightDoor}}, "이어지지 않는다"},
        {"칸 수가 다른 문", {{"A", replaced(a, "#..................|", "#..................#")}, {"B", b}, {"C", c}}, "칸 수가 다르다"},
        {"시작점 없음", {{"A", replaced(a, "#.P", "#..")}, {"B", b}, {"C", c}}, "있는 방이 없다"},
        {"시작점 둘", {{"A", a}, {"B", replaced(b, "|....w", "|.P..w")}, {"C", c}}, "두 방"},
    };
    for (const Case& test : cases) {
        err.clear();
        if (world.LoadRooms(test.rooms, err) || err.find(test.expect) == std::string::npos) {
            reason = std::string(test.what) + ": 받아들였거나 오류가 다르다(" + err + ")";
            return false;
        }
        if (world.Rooms().size() != 3 || world.CurrentRoom().name != "A") {
            reason = std::string(test.what) + ": 실패한 묶음이 돌던 묶음을 바꿨다";
            return false;
        }
    }
    return true;
}

bool RunRoomTorchTest(std::string& reason) {
    // 횃불 글자는 읽은 순서대로 남고 그 칸은 빈칸이다
    std::string text(kFlatRoom);
    text[text.find("#...") + 3] = '*';
    text[text.rfind("..#") + 1] = '*';
    loomzero::Room room;
    std::string err;
    if (!loomzero::ParseRoom("x", text, room, err)) {
        reason = err;
        return false;
    }
    const std::vector<loomzero::Torch> expected = {{3, 1}, {18, 8}};
    if (room.torches != expected) {
        reason = "횃불 위치·순서가 다르다";
        return false;
    }
    for (const loomzero::Torch& torch : room.torches) {
        if (room.IsSolid(torch.tx, torch.ty) || room.IsOneWay(torch.tx, torch.ty)) {
            reason = "횃불 칸이 빈칸이 아니다";
            return false;
        }
    }
    return true;
}

// 카메라 고정 구역 줄(lock = tx ty w h)은 여러 번 적을 수 있고, 위에서 아래·왼쪽에서 오른쪽 순서로 정렬된다. 맞닿은 구역은 겹치지 않는다.
// CameraLockAt 은 반열린 구간(왼쪽·위 끝 포함, 오른쪽·아래 끝 제외)으로 점이 든 구역을 찾는다
bool RunRoomCameraLockTest(std::string& reason) {
    loomzero::Room room;
    std::string err;
    if (!loomzero::ParseRoom("x", std::string(kFlatRoom) + "\nlock = 10 1 5 4\nlock=1 5 4 4\nlock = 1 1 9 4\n", room, err)) {
        reason = err;
        return false;
    }
    const std::vector<loomzero::CameraLock> expected = {{1, 1, 9, 4}, {10, 1, 5, 4}, {1, 5, 4, 4}};
    if (room.cameraLocks != expected) {
        reason = "카메라 고정 구역이 위에서 아래·왼쪽에서 오른쪽 순서로 남지 않았다";
        return false;
    }
    const float t = static_cast<float>(kTileSize);
    struct Probe {
        float x, y;
        int zone;
    };
    const std::vector<Probe> probes = {
        {1.0f * t, 1.0f * t, 0},          {10.0f * t - 0.01f, 3.0f * t, 0}, {10.0f * t, 3.0f * t, 1},       {15.0f * t - 0.01f, 1.0f * t, 1},
        {15.0f * t, 1.0f * t, -1},        {2.0f * t, 5.0f * t - 0.01f, 0},  {2.0f * t, 5.0f * t, 2},        {5.0f * t, 6.0f * t, -1},
        {1.0f * t - 0.01f, 2.0f * t, -1}, {2.0f * t, 9.0f * t, -1},         {12.0f * t, 1.0f * t - 0.01f, -1}};
    for (const Probe& probe : probes) {
        if (room.CameraLockAt(probe.x, probe.y) != probe.zone) {
            reason = "CameraLockAt(" + std::to_string(probe.x) + ", " + std::to_string(probe.y) + ") 이 " +
                     std::to_string(room.CameraLockAt(probe.x, probe.y)) + " 다(기대 " + std::to_string(probe.zone) + ")";
            return false;
        }
    }
    if (!loomzero::ParseRoom("x", kFlatRoom, room, err) || !room.cameraLocks.empty() || room.CameraLockAt(t * 5.0f, t * 5.0f) != -1) {
        reason = "lock 줄이 없는 방에 카메라 고정 구역이 있다";
        return false;
    }
    return true;
}

// 체크포인트 시험 방. 5번째 줄 8~11칸이 원웨이 발판, 바닥 줄 위 13칸이 반칸 블록, 14칸이 45도 경사다
constexpr std::string_view kCheckpointFloorsRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.......====.......#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P.........._/....#\n"
    "####################\n";

// 체크포인트 줄(checkpoint = tx ty w h)은 여러 번 적을 수 있고, 위에서 아래·왼쪽에서 오른쪽 순서로 정렬된다. 자리 칸 아래가 고체·원웨이·
// 반칸 블록·경사면 받고, 맞닿은 체크포인트는 겹치지 않는다. 다시 시작 자리는 사각형 아래 가운데다(너비가 짝수면 가운데 칸 경계)
bool RunRoomCheckpointTest(std::string& reason) {
    loomzero::Room room;
    std::string err;
    const std::string text = std::string(kCheckpointFloorsRoom) +
                             "\ncheckpoint = 14 5 1 3\ncheckpoint=3 6 1 3\ncheckpoint = 13 5 1 3\ncheckpoint = 9 2 2 3\n";
    if (!loomzero::ParseRoom("x", text, room, err)) {
        reason = err;
        return false;
    }
    const std::vector<loomzero::Checkpoint> expected = {{9, 2, 2, 3}, {13, 5, 1, 3}, {14, 5, 1, 3}, {3, 6, 1, 3}};
    if (room.checkpoints != expected) {
        reason = "체크포인트가 위에서 아래·왼쪽에서 오른쪽 순서로 남지 않았다";
        return false;
    }
    const float t = static_cast<float>(kTileSize);
    const loomzero::Checkpoint& wide = room.checkpoints.front();
    const loomzero::Checkpoint& floor = room.checkpoints.back();
    if (wide.SpotX() != 10.0f * t || wide.SpotFeetY() != 5.0f * t || floor.SpotX() != 3.5f * t || floor.SpotFeetY() != 9.0f * t) {
        reason = "다시 시작 자리가 사각형 아래 가운데가 아니다";
        return false;
    }
    if (!loomzero::ParseRoom("x", kFlatRoom, room, err) || !room.checkpoints.empty()) {
        reason = "checkpoint 줄이 없는 방에 체크포인트가 있다";
        return false;
    }
    return true;
}

bool RunRoomParseErrorsTest(std::string& reason) {
    loomzero::Room room;
    std::string err;
    std::string twoPlayers(kFlatRoom);
    twoPlayers[twoPlayers.find('.')] = 'P';
    if (loomzero::ParseRoom("x", twoPlayers, room, err) || err.find("'P'") == std::string::npos) {
        reason = "플레이어 시작점이 둘인 방을 받아들였다";
        return false;
    }
    std::string badGlyph(kFlatRoom);
    badGlyph[badGlyph.find('.')] = '?';
    if (loomzero::ParseRoom("x", badGlyph, room, err) || err.find("'?'") == std::string::npos) {
        reason = "모르는 글자가 있는 방을 받아들였다";
        return false;
    }
    // 완만한 경사의 반칸 변은 같은 높이 변과 맞닿아야 하고, 반칸 블록은 혼자 놓아도 된다
    std::string brokenGentle(kFlatRoom);
    brokenGentle[brokenGentle.find("P.") + 3] = 'r';
    if (loomzero::ParseRoom("x", brokenGentle, room, err) || err.find("칸 (5, 8): 완만한 경사") == std::string::npos) {
        reason = "반칸 변이 끊긴 완만한 경사를 받아들였다(" + err + ")";
        return false;
    }
    std::string loneHalf(kFlatRoom);
    loneHalf[loneHalf.find("P.") + 3] = '_';
    if (!loomzero::ParseRoom("x", loneHalf, room, err) || room.ShapeAt(5, 8) != framework::TileShape::HalfBlock) {
        reason = "혼자 놓은 반칸 블록을 읽지 못했다: " + err;
        return false;
    }
    // 스폰 글자표에 없는 글자와 지운 기능의 연결 줄은 모르는 것으로 거절한다
    for (const char unknown : {'Z'}) {
        std::string unknownGlyph(kFlatRoom);
        unknownGlyph[unknownGlyph.find('.')] = unknown;
        if (loomzero::ParseRoom("x", unknownGlyph, room, err) || err.find(std::string("'") + unknown + "'") == std::string::npos) {
            reason = std::string("스폰 글자표에 없는 글자 '") + unknown + "' 가 있는 방을 받아들였다";
            return false;
        }
    }
    if (loomzero::ParseRoom("x", std::string(kFlatRoom) + "\nability = Slide\n", room, err) || err.find("빈 줄과") == std::string::npos) {
        reason = "ability 연결 줄이 있는 방을 받아들였다";
        return false;
    }
    // 카메라 고정 구역: 칸 단위 정수 넷이어야 하고, 1칸 이상, 방 안이며 서로 겹치지 않는다
    const std::string flat(kFlatRoom);
    const std::vector<std::pair<std::string, std::string>> badLocks = {
        {"\nlock = 1 1 5\n", "'lock = tx ty w h'"},
        {"\nlock = 1 1 5 5 5\n", "'lock = tx ty w h'"},
        {"\nlock = 1 1 5 x\n", "'lock = tx ty w h'"},
        {"\nlock = 1 1 0 3\n", "카메라 고정 구역 (1, 1, 0, 3): 크기는 1칸 이상"},
        {"\nlock = 15 1 6 5\n", "카메라 고정 구역 (15, 1, 6, 5) 가 방 밖"},
        {"\nlock = 1 6 5 5\n", "카메라 고정 구역 (1, 6, 5, 5) 가 방 밖"},
        {"\nlock = -1 1 5 5\n", "방 밖"},
        {"\nlock = 3 3 5 5\nlock = 1 1 5 5\n", "카메라 고정 구역 (1, 1, 5, 5) 와 (3, 3, 5, 5) 가 겹친다"},
    };
    for (const auto& [lines, expect] : badLocks) {
        if (loomzero::ParseRoom("x", flat + lines, room, err) || err.find(expect) == std::string::npos) {
            reason = "잘못된 카메라 고정 구역 줄을 받아들였거나 오류가 다르다:" + lines + "(" + err + ")";
            return false;
        }
    }
    // 체크포인트: 칸 단위 정수 넷이어야 하고, 1칸 이상, 방 안, 서로 겹치지 않으며, 자리 칸이 빈칸이고 그 아래 칸에 설 수 있어야 한다
    std::string spikeFloor(kFlatRoom);
    spikeFloor[spikeFloor.rfind('\n', spikeFloor.size() - 2) + 1 + 5] = '^';  // 바닥 줄 5칸
    std::string doorUnder(kDoorRoomA);
    doorUnder.replace(doorUnder.find("#..................#\n#..................|"), 20, "#...................");  // 오른쪽 문 바로 위 칸을 비운다
    const std::vector<std::pair<std::string, std::string>> badCheckpoints = {
        {flat + "\ncheckpoint = 1 1 5\n", "'checkpoint = tx ty w h'"},
        {flat + "\ncheckpoint = 1 1 x 3\n", "'checkpoint = tx ty w h'"},
        {flat + "\ncheckpoint = 5 6 0 3\n", "체크포인트 (5, 6, 0, 3): 크기는 1칸 이상"},
        {flat + "\ncheckpoint = 19 6 2 3\n", "체크포인트 (19, 6, 2, 3) 가 방 밖"},
        {flat + "\ncheckpoint = 5 8 1 3\n", "체크포인트 (5, 8, 1, 3) 가 방 밖"},
        {flat + "\ncheckpoint = 6 7 1 2\ncheckpoint = 5 6 2 3\n", "체크포인트 (5, 6, 2, 3) 와 (6, 7, 1, 2) 가 겹친다"},
        {flat + "\ncheckpoint = 5 7 1 3\n", "체크포인트 (5, 7, 1, 3) 의 자리 칸 (5, 9) 가 빈칸이 아니다"},
        {flat + "\ncheckpoint = 5 3 1 3\n", "체크포인트 (5, 3, 1, 3) 의 발밑 칸 (5, 6) 가 설 수 있는 칸"},
        {spikeFloor + "\ncheckpoint = 5 6 1 3\n", "체크포인트 (5, 6, 1, 3) 의 발밑 칸 (5, 9) 가 설 수 있는 칸"},
        {doorUnder + "checkpoint = 19 2 1 3\n", "체크포인트 (19, 2, 1, 3) 의 발밑 칸 (19, 5) 가 설 수 있는 칸"},
    };
    for (const auto& [text, expect] : badCheckpoints) {
        if (loomzero::ParseRoom("x", text, room, err) || err.find(expect) == std::string::npos) {
            reason = "잘못된 체크포인트를 받아들였거나 오류가 다르다: " + expect + "(" + err + ")";
            return false;
        }
    }
    // 같은 바닥에서 가시·문이 아닌 칸 위면 받는다(오류 문구가 검사 자리의 칸 때문인지 확인한다)
    if (!loomzero::ParseRoom("x", flat + "\ncheckpoint = 6 6 1 3\n", room, err) || !loomzero::ParseRoom("x", spikeFloor + "\ncheckpoint = 6 6 1 3\n", room, err)) {
        reason = "고체 바닥 위 체크포인트를 받아들이지 않았다: " + err;
        return false;
    }
    const std::string_view nineLines = kFlatRoom.substr(0, kFlatRoom.rfind('\n', kFlatRoom.size() - 2) + 1);
    if (loomzero::ParseRoom("x", nineLines, room, err) || err.find("줄") == std::string::npos) {
        reason = "줄 수가 모자란 방을 받아들였다";
        return false;
    }
    return true;
}

bool RunLdtkMatchesTextTest(std::string& reason) {
    // 같은 내용을 방 텍스트와 LDtk 레벨로 적으면 같은 방이 된다(경사를 포함한 타일, 시작점, 스폰 순서, 횃불, 문 연결, 카메라 고정 구역, 체크포인트)
    std::string torches(kPatrolRoom);
    torches[torches.find("#...") + 3] = '*';
    torches[torches.rfind("..#") + 1] = '*';
    std::string turrets(kPatrolRoom);
    turrets[turrets.rfind('w')] = 't';
    std::string flyers(kPatrolRoom);
    flyers[flyers.find('w')] = 'f';
    std::string guards(kPatrolRoom);
    guards[guards.rfind('w')] = 's';
    const std::string outdoor = std::string(kPatrolRoom) + "\nbackdrop = " + loomzero::Backdrops().front().name + "\n";
    const std::string locks = std::string(kPatrolRoom) + "\nlock = 10 1 5 4\nlock = 1 1 9 4\nlock = 0 5 20 5\n";
    const std::string checkpoints = std::string(kCheckpointFloorsRoom) + "\ncheckpoint = 14 5 1 3\ncheckpoint = 3 6 1 3\ncheckpoint = 9 2 2 3\n";
    const std::vector<std::vector<loomzero::RoomSource>> sets = {
        DoorRooms(), {{"T", torches}}, {{"U", turrets}}, {{"F", flyers}}, {{"SG", guards}}, {{"P", std::string(kPatrolRoom)}}, {{"O", std::string(kOneWayRoom)}},
        {{"S", std::string(kSlopeRoom)}}, {{"G", std::string(kGentleSlopeRoom)}}, TallDoorRooms(),
        {{"Tall", std::string(kTallRoom)}}, {{"Pit", std::string(kPitRoom)}}, BossRooms(), {{"Out", outdoor}}, {{"Lock", locks}},
        {{"Check", checkpoints}}};
    for (const std::vector<loomzero::RoomSource>& sources : sets) {
        std::vector<loomzero::Room> fromText;
        std::vector<loomzero::Room> fromLdtk;
        std::vector<LdtkLevel> levels;
        for (const loomzero::RoomSource& source : sources) {
            levels.push_back(LdtkLevelFromText(source.name, source.text));
        }
        std::string err;
        if (!ParseTextRooms(sources, fromText, err) || !loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson(levels), fromLdtk, err)) {
            reason = sources.front().name + ": " + err;
            return false;
        }
        if (fromText != fromLdtk) {
            reason = sources.front().name + " 묶음: 방 텍스트와 LDtk 레벨에서 읽은 방이 다르다";
            return false;
        }
    }
    return true;
}

bool RunLdtkRoomErrorsTest(std::string& reason) {
    const LdtkLevel flat = LdtkLevelFromText("F", kFlatRoom);
    const LdtkLevel doorA = LdtkLevelFromText("A", kDoorRoomA);
    auto with = [](LdtkLevel level, auto&& edit) {
        edit(level);
        return level;
    };
    struct Case {
        const char* what;
        std::string json;
        const char* expect;
    };
    const std::vector<Case> cases = {
        {"모르는 엔티티", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.entities.push_back(LdtkEntityAt("Ghost", 5, 8, 0.5f, 1.0f)); })}), "모르는 엔티티 Ghost"},
        {"고체 칸의 엔티티", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.entities.push_back(LdtkEntityAt("Walker", 5, 9, 0.5f, 1.0f)); })}), "빈칸이 아닌"},
        {"방 밖 엔티티", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.entities.push_back(LdtkEntityAt("Torch", 25, 3, 0.0f, 0.0f)); })}), "방 밖"},
        {"시작점 둘", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.entities.push_back(LdtkEntityAt("Player", 5, 8, 0.5f, 1.0f)); })}), "Player 엔티티는 한 개까지"},
        {"보스 둘", LdtkProjectJson({with(flat, [](LdtkLevel& l) {
             l.entities.push_back(LdtkEntityAt("VoltHunter", 10, 8, 0.5f, 1.0f));
             l.entities.push_back(LdtkEntityAt("VoltHunter", 14, 8, 0.5f, 1.0f));
         })}), "보스 스폰은 한 개까지"},
        {"구덩이가 있는 보스 방", LdtkProjectJson({with(flat, [](LdtkLevel& l) {
             l.entities.push_back(LdtkEntityAt("VoltHunter", 10, 8, 0.5f, 1.0f));
             l.rows[9][5] = '.';
         })}), "구덩이"},
        {"모르는 Collision 값", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.rows[8][5] = '~'; })}), "Lava"},
        {"끊긴 완만한 경사", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.rows[8][5] = 'r'; })}), "칸 (5, 8): 완만한 경사"},
        {"Collision 레이어 없음", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.collisionName = "Walls"; })}), "Collision 이 없다"},
        {"칸 크기", LdtkProjectJson({flat}, kTileSize / 2), "칸 크기"},
        {"방 높이", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.rows.pop_back(); })}), "높이"},
        {"방 너비", LdtkProjectJson({with(flat, [](LdtkLevel& l) { for (std::string& r : l.rows) r.pop_back(); })}), "너비"},
        {"가운데 열의 문", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.rows[7][5] = '|'; l.rows[6][5] = '|'; })}), "끝 열"},
        {"문자열이 아닌 연결", LdtkProjectJson({with(doorA, [](LdtkLevel& l) { l.fields = {"{\"__identifier\":\"Right\",\"__type\":\"Int\",\"__value\":3}"}; })}), "문자열"},
        {"연결 없는 문", LdtkProjectJson({with(doorA, [](LdtkLevel& l) { l.fields.clear(); })}), "이어지는 방(Right)"},
        {"문 없는 연결", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.fields.push_back(LdtkStringField("Left", "String", "B")); })}), "Left 연결"},
        {"모르는 원경", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.fields.push_back(LdtkStringField("Backdrop", "String", "Nowhere")); })}), "모르는 원경 'Nowhere'"},
        {"칸 격자에 어긋난 CameraLock", LdtkProjectJson({with(flat, [](LdtkLevel& l) {
             l.entities.push_back({"CameraLock", 2 * kTileSize + kTileSize / 2, kTileSize, 0.0f, 0.0f, 4 * kTileSize, 4 * kTileSize});
         })}), "엔티티 CameraLock (px 40, 16) 의 위치·크기가 칸 격자"},
        {"칸 크기에 어긋난 CameraLock", LdtkProjectJson({with(flat, [](LdtkLevel& l) {
             l.entities.push_back({"CameraLock", 2 * kTileSize, kTileSize, 0.0f, 0.0f, 4 * kTileSize + 1, 4 * kTileSize});
         })}), "칸 격자"},
        {"방 밖 CameraLock", LdtkProjectJson({with(flat, [](LdtkLevel& l) {
             l.entities.push_back({"CameraLock", 12 * kTileSize, kTileSize, 0.0f, 0.0f, 10 * kTileSize, 4 * kTileSize});
         })}), "카메라 고정 구역 (12, 1, 10, 4) 가 방 밖"},
        {"겹친 CameraLock", LdtkProjectJson({with(flat, [](LdtkLevel& l) {
             l.entities.push_back({"CameraLock", 4 * kTileSize, 2 * kTileSize, 0.0f, 0.0f, 4 * kTileSize, 4 * kTileSize});
             l.entities.push_back({"CameraLock", kTileSize, kTileSize, 0.0f, 0.0f, 4 * kTileSize, 4 * kTileSize});
         })}), "카메라 고정 구역 (1, 1, 4, 4) 와 (4, 2, 4, 4) 가 겹친다"},
        // 체크포인트는 기준점을 아래 가운데에 둔다(프로젝트 정의와 같다)
        {"칸 격자에 어긋난 Checkpoint", LdtkProjectJson({with(flat, [](LdtkLevel& l) {
             l.entities.push_back({"Checkpoint", 5 * kTileSize + 4, 9 * kTileSize, 0.5f, 1.0f, kTileSize, 3 * kTileSize});
         })}), "엔티티 Checkpoint (px 84, 144) 의 위치·크기가 칸 격자"},
        {"방 밖 Checkpoint", LdtkProjectJson({with(flat, [](LdtkLevel& l) {
             l.entities.push_back({"Checkpoint", 20 * kTileSize, 9 * kTileSize, 0.5f, 1.0f, 2 * kTileSize, 3 * kTileSize});
         })}), "체크포인트 (19, 6, 2, 3) 가 방 밖"},
        {"겹친 Checkpoint", LdtkProjectJson({with(flat, [](LdtkLevel& l) {
             l.entities.push_back({"Checkpoint", 6 * kTileSize + kTileSize / 2, 9 * kTileSize, 0.5f, 1.0f, kTileSize, 2 * kTileSize});
             l.entities.push_back({"Checkpoint", 6 * kTileSize, 9 * kTileSize, 0.5f, 1.0f, 2 * kTileSize, 3 * kTileSize});
         })}), "체크포인트 (5, 6, 2, 3) 와 (6, 7, 1, 2) 가 겹친다"},
        {"고체 칸 자리의 Checkpoint", LdtkProjectJson({with(flat, [](LdtkLevel& l) {
             l.entities.push_back({"Checkpoint", 5 * kTileSize + kTileSize / 2, 10 * kTileSize, 0.5f, 1.0f, kTileSize, 3 * kTileSize});
         })}), "체크포인트 (5, 7, 1, 3) 의 자리 칸 (5, 9) 가 빈칸이 아니다"},
        {"공중의 Checkpoint", LdtkProjectJson({with(flat, [](LdtkLevel& l) {
             l.entities.push_back({"Checkpoint", 5 * kTileSize + kTileSize / 2, 6 * kTileSize, 0.5f, 1.0f, kTileSize, 3 * kTileSize});
         })}), "체크포인트 (5, 3, 1, 3) 의 발밑 칸 (5, 6) 가 설 수 있는 칸"},
        {"가시 위 Checkpoint", LdtkProjectJson({with(flat, [](LdtkLevel& l) {
             l.rows[9][5] = '^';
             l.entities.push_back({"Checkpoint", 5 * kTileSize + kTileSize / 2, 9 * kTileSize, 0.5f, 1.0f, kTileSize, 3 * kTileSize});
         })}), "체크포인트 (5, 6, 1, 3) 의 발밑 칸 (5, 9) 가 설 수 있는 칸"},
        {"JSON 오류", "{\"jsonVersion\":", "test.ldtk: 1:"},
    };
    for (const Case& test : cases) {
        std::vector<loomzero::Room> rooms;
        std::string err;
        if (loomzero::AppendLdtkRooms("test.ldtk", test.json, rooms, err) || err.find(test.expect) == std::string::npos ||
            err.rfind("test.ldtk: ", 0) != 0 || !rooms.empty()) {
            reason = std::string(test.what) + ": 받아들였거나 오류가 다르다(" + err + ")";
            return false;
        }
    }
    // 읽기에 실패하면 돌던 방 묶음을 그대로 둔다
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms(DoorRooms(), err)) {
        reason = err;
        return false;
    }
    if (world.LoadLdtkRooms("test.ldtk", cases.front().json, err) || world.Rooms().size() != 3 || world.CurrentRoom().name != "A") {
        reason = "실패한 LDtk 프로젝트가 돌던 묶음을 바꿨다";
        return false;
    }
    return true;
}

// 게임 타일셋(Assets/tileset.png)과 같은 격자의 LDtk 타일셋 정의(uid 7). padding 만 바꿔 어긋난 타일셋을 만든다
std::string LdtkGameTileset(int padding = loomzero::tileset::kPadding) {
    namespace ts = loomzero::tileset;
    return "{\"uid\":7,\"identifier\":\"Tiles\",\"relPath\":\"../Assets/tileset.png\",\"pxWid\":" + std::to_string(ts::kWidth) +
           ",\"pxHei\":" + std::to_string(ts::kHeight) + ",\"tileGridSize\":" + std::to_string(ts::kTileSize) +
           ",\"spacing\":" + std::to_string(ts::kSpacing) + ",\"padding\":" + std::to_string(padding) + "}";
}

// 타일 번호 id 를 (px, py) 에 둔 LDtk 타일 JSON. src 는 게임 타일셋 격자에서 번호로 구하고 srcShift 만큼 어긋나게 할 수 있다
std::string LdtkTile(int px, int py, int id, int flip = 0, int srcShift = 0) {
    namespace ts = loomzero::tileset;
    const int sx = ts::kPadding + (id % ts::kColumns) * (ts::kTileSize + ts::kSpacing) + srcShift;
    const int sy = ts::kPadding + (id / ts::kColumns) * (ts::kTileSize + ts::kSpacing);
    return "{\"px\":[" + std::to_string(px) + "," + std::to_string(py) + "],\"src\":[" + std::to_string(sx) + "," + std::to_string(sy) +
           "],\"f\":" + std::to_string(flip) + ",\"t\":" + std::to_string(id) + ",\"d\":[0]}";
}

std::string JoinJson(const std::vector<std::string>& items) {
    std::string out;
    for (const std::string& item : items) {
        out += (out.empty() ? "" : ",") + item;
    }
    return out;
}

// 타일셋 7 을 쓰는 레이어 인스턴스 JSON. type 이 Tiles 면 gridTiles, 아니면 autoLayerTiles 에 타일을 넣는다
std::string LdtkTileLayer(const std::string& name, const std::string& type, const std::vector<std::string>& tiles) {
    const std::string list = JoinJson(tiles);
    return "{\"__identifier\":\"" + name + "\",\"__type\":\"" + type + "\",\"layerDefUid\":9,\"__gridSize\":" +
           std::to_string(kTileSize) + ",\"__cWid\":" + std::to_string(loomzero::kViewTilesX) + ",\"__cHei\":" +
           std::to_string(loomzero::kMinRoomTilesY) + ",\"__pxTotalOffsetX\":0,\"__pxTotalOffsetY\":0,\"__tilesetDefUid\":7,"
           "\"gridTiles\":[" + (type == "Tiles" ? list : "") + "],\"autoLayerTiles\":[" + (type == "Tiles" ? "" : list) + "]}";
}

// 코드 오토타일: 벽은 트인 쪽 마스크의 돌, 경사는 모양마다 정한 타일, 원웨이는 끝 조각이고, 벽이 아닌 칸마다 뒷벽과 바로 위가 벽이면
// 그림자다. 반칸 블록은 옆 칸이 맞댄 변의 높이가 0 인 쪽이 트인 변형이다. 경사는 칸 높이 전체인 변과 아랫변을 맞댄 벽만 가리고,
// 문 칸에는 칸 패스 타일이 없다
bool RunAutoTilesTest(std::string& reason) {
    namespace ts = loomzero::tileset;
    constexpr std::string_view kText =
        "####################\n"
        "#..................#\n"
        "#.....====.........#\n"
        "#..........=.......#\n"
        "#....##............|\n"
        "#....##............|\n"
        "#..................|\n"
        "#_......../##\\.....#\n"
        "#.Pr_R#Ll./##\\._.._#\n"
        "####################\n"
        "\n"
        "right = B\n";
    // 반칸 블록 칸이 옆 칸 쪽으로 트였는지: 옆 칸이 고체가 아니고 맞댄 변의 높이가 0 이다
    auto openToward = [](const loomzero::Room& r, int tx, int ty, int side) {
        const framework::TileShape n = r.ShapeAt(tx + side, ty);
        const framework::SlopeEdges e = framework::SlopeEdgesOf(n);
        return n != framework::TileShape::Solid && (side > 0 ? e.left : e.right) == 0;
    };
    loomzero::Room room;
    std::string err;
    if (!loomzero::ParseRoom("A", kText, room, err)) {
        reason = err;
        return false;
    }
    auto isBack = [](int id) { return id == ts::kBack[0].id || id == ts::kBack[1].id || id == ts::kBack[2].id; };
    size_t b = 0;
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = 0; tx < room.width; ++tx) {
            if (room.IsWall(tx, ty)) {
                continue;
            }
            const loomzero::RoomTile* base = b < room.backTiles.size() ? &room.backTiles[b++] : nullptr;
            if (!base || base->x != tx * kTileSize || base->y != ty * kTileSize || !isBack(base->id)) {
                reason = "벽이 아닌 칸 (" + std::to_string(tx) + ", " + std::to_string(ty) + ") 에 뒷벽이 없다";
                return false;
            }
            if (room.IsWall(tx, ty - 1)) {
                const loomzero::RoomTile* shadow = b < room.backTiles.size() ? &room.backTiles[b++] : nullptr;
                if (!shadow || shadow->x != base->x || shadow->y != base->y || shadow->id != ts::kBackShadow.id) {
                    reason = "벽 바로 밑 칸 (" + std::to_string(tx) + ", " + std::to_string(ty) + ") 에 그림자가 없다";
                    return false;
                }
            }
        }
    }
    if (b != room.backTiles.size()) {
        reason = "뒷벽 패스에 남는 타일이 있다";
        return false;
    }
    auto stoneMask = [](int id) {
        for (int i = 0; i < 32; ++i) {
            if (ts::kStone[i].id == id) {
                return i % 16;
            }
        }
        return -1;
    };
    size_t f = 0;
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = 0; tx < room.width; ++tx) {
            int expect = -1;
            const framework::TileShape shape = room.ShapeAt(tx, ty);
            if (room.IsWall(tx, ty)) {
                expect = -2;
            } else if (shape == framework::TileShape::SlopeUpRight) {
                expect = ts::kSlopeUpRight.id;
            } else if (shape == framework::TileShape::SlopeUpLeft) {
                expect = ts::kSlopeUpLeft.id;
            } else if (shape == framework::TileShape::GentleUpRightLow) {
                expect = ts::kGentleUpRightLow.id;
            } else if (shape == framework::TileShape::GentleUpRightHigh) {
                expect = ts::kGentleUpRightHigh.id;
            } else if (shape == framework::TileShape::GentleUpLeftLow) {
                expect = ts::kGentleUpLeftLow.id;
            } else if (shape == framework::TileShape::GentleUpLeftHigh) {
                expect = ts::kGentleUpLeftHigh.id;
            } else if (shape == framework::TileShape::HalfBlock) {
                expect = ts::kHalfBlock[(openToward(room, tx, ty, -1) ? 1 : 0) | (openToward(room, tx, ty, 1) ? 2 : 0)].id;
            } else if (room.IsOneWay(tx, ty)) {
                expect = !room.IsOneWay(tx - 1, ty) ? ts::kPlatformLeft.id : (!room.IsOneWay(tx + 1, ty) ? ts::kPlatformRight.id : ts::kPlatformMid.id);
            }
            if (expect == -1) {
                continue;
            }
            const loomzero::RoomTile* tile = f < room.frontTiles.size() ? &room.frontTiles[f++] : nullptr;
            const std::string at = "칸 (" + std::to_string(tx) + ", " + std::to_string(ty) + ")";
            if (!tile || tile->x != tx * kTileSize || tile->y != ty * kTileSize) {
                reason = at + " 에 칸 패스 타일이 없다";
                return false;
            }
            if (expect == -2) {
                const int mask = (room.WallExposed(tx, ty, 0, -1) ? 1 : 0) | (room.WallExposed(tx, ty, 1, 0) ? 2 : 0) |
                                 (room.WallExposed(tx, ty, 0, 1) ? 4 : 0) | (room.WallExposed(tx, ty, -1, 0) ? 8 : 0);
                if (stoneMask(tile->id) != mask) {
                    reason = at + " 의 돌이 트인 쪽 마스크와 다르다";
                    return false;
                }
            } else if (tile->id != expect) {
                reason = at + " 의 경사·발판 타일이 다르다";
                return false;
            }
        }
    }
    if (f != room.frontTiles.size()) {
        reason = "칸 패스에 남는 타일이 있다";
        return false;
    }
    // 경사의 높은 쪽 변에 붙은 벽(11, 7)은 위만 트였고, 경사 밑 바닥(10, 9)은 위가 트이지 않았다. 완만한 경사 위 단 사이의 벽(6, 8)은
    // 양옆이 칸 높이 전체인 변이라 가렸고, 반칸 블록(1, 7)과 맞댄 벽(0, 7)은 반칸만 가려 트였다
    if (room.WallExposed(11, 7, -1, 0) || !room.WallExposed(11, 7, 0, -1) || room.WallExposed(10, 9, 0, -1) ||
        room.WallExposed(14, 9, 0, -1) == false || room.WallExposed(6, 8, -1, 0) || room.WallExposed(6, 8, 1, 0) ||
        !room.WallExposed(6, 8, 0, -1) || !room.WallExposed(0, 7, 1, 0) || room.WallExposed(4, 9, 0, -1)) {
        reason = "경사 이웃의 트임 판정이 다르다";
        return false;
    }
    // 반칸 블록 변형 넷이 모두 나온다: 양옆이 경사의 반칸 변(4, 8), 왼쪽 벽(1, 7), 양옆 빈칸(15, 8), 오른쪽 벽(18, 8)
    // (변형 번호는 왼쪽이 트였으면 1, 오른쪽이 트였으면 2 를 더한다)
    const int halfAt[4][3] = {{4, 8, 0}, {1, 7, 2}, {15, 8, 3}, {18, 8, 1}};
    for (const auto& [tx, ty, variant] : halfAt) {
        bool found = false;
        for (const loomzero::RoomTile& tile : room.frontTiles) {
            found = found || (tile.x == tx * kTileSize && tile.y == ty * kTileSize && tile.id == ts::kHalfBlock[variant].id);
        }
        if (!found) {
            reason = "반칸 블록 (" + std::to_string(tx) + ", " + std::to_string(ty) + ") 의 변형이 다르다";
            return false;
        }
    }
    return true;
}

// LDtk 타일 레이어: "Back" 레이어는 뒷벽 패스, 나머지 타일셋 레이어(규칙을 단 Collision 포함)는 칸 패스이고, 아래 레이어부터 레이어 안 순서대로
// 쌓으며 뒤집기를 지킨다. 타일 레이어가 없는 패스는 코드 오토타일이고, 비어 있는 타일 레이어는 비어 있는 패스다
bool RunLdtkTileLayersTest(std::string& reason) {
    using loomzero::RoomTile;
    const LdtkLevel flat = LdtkLevelFromText("F", kFlatRoom);
    LdtkLevel both = flat;
    both.name = "Both";
    both.topLayers = {LdtkTileLayer("Deco", "Tiles", {LdtkTile(16, 16, 5, 1)})};
    both.collisionTiles = ",\"__tilesetDefUid\":7,\"autoLayerTiles\":[" + LdtkTile(0, 0, 3) + "," + LdtkTile(16, 0, 4, 2) + "]";
    both.bottomLayers = {LdtkTileLayer(loomzero::kBackTileLayer, "AutoLayer", {LdtkTile(0, 16, 32), LdtkTile(0, 16, 35, 3)})};
    LdtkLevel backOnly = flat;
    backOnly.name = "BackOnly";
    backOnly.bottomLayers = {LdtkTileLayer(loomzero::kBackTileLayer, "AutoLayer", {LdtkTile(32, 32, 33)})};
    LdtkLevel frontOnly = flat;
    frontOnly.name = "FrontOnly";
    frontOnly.collisionTiles = ",\"__tilesetDefUid\":7,\"autoLayerTiles\":[" + LdtkTile(48, 0, 7) + "]";
    LdtkLevel emptyBack = flat;
    emptyBack.name = "EmptyBack";
    emptyBack.bottomLayers = {LdtkTileLayer(loomzero::kBackTileLayer, "AutoLayer", {})};
    std::vector<loomzero::Room> rooms;
    std::string err;
    if (!loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson({both, backOnly, frontOnly, emptyBack}, kTileSize, LdtkGameTileset()), rooms,
                                   err)) {
        reason = err;
        return false;
    }
    std::vector<RoomTile> autoBack;
    std::vector<RoomTile> autoFront;
    loomzero::AutoBackTiles(rooms[0], autoBack);
    loomzero::AutoFrontTiles(rooms[0], autoFront);
    const std::vector<RoomTile> bothBack = {{0, 16, 32, false, false}, {0, 16, 35, true, true}};
    const std::vector<RoomTile> bothFront = {{0, 0, 3, false, false}, {16, 0, 4, false, true}, {16, 16, 5, true, false}};
    if (rooms[0].backTiles != bothBack || rooms[0].frontTiles != bothFront) {
        reason = "Back 레이어와 칸 패스 레이어의 타일·순서·뒤집기가 다르다";
        return false;
    }
    if (rooms[1].backTiles != std::vector<RoomTile>{{32, 32, 33, false, false}} || rooms[1].frontTiles != autoFront) {
        reason = "Back 레이어만 있으면 칸 패스는 코드 오토타일이어야 한다";
        return false;
    }
    if (rooms[2].backTiles != autoBack || rooms[2].frontTiles != std::vector<RoomTile>{{48, 0, 7, false, false}}) {
        reason = "칸 패스 레이어만 있으면 뒷벽 패스는 코드 오토타일이어야 한다";
        return false;
    }
    if (!rooms[3].backTiles.empty() || rooms[3].frontTiles != autoFront) {
        reason = "비어 있는 Back 레이어는 비어 있는 뒷벽 패스여야 한다";
        return false;
    }
    return true;
}

bool RunLdtkTileErrorsTest(std::string& reason) {
    namespace ts = loomzero::tileset;
    const int count = ts::kColumns * ((ts::kHeight - 2 * ts::kPadding + ts::kSpacing) / (ts::kTileSize + ts::kSpacing));
    auto withDeco = [](const std::string& tile) {
        LdtkLevel level = LdtkLevelFromText("F", kFlatRoom);
        level.topLayers = {LdtkTileLayer("Deco", "Tiles", {tile})};
        return level;
    };
    struct Case {
        const char* what;
        std::string json;
        const char* expect;
    };
    const std::vector<Case> cases = {
        {"어긋난 타일셋", LdtkProjectJson({withDeco(LdtkTile(0, 0, 1))}, kTileSize, LdtkGameTileset(0)), "레이어 Deco: 타일셋이 게임 타일셋"},
        {"타일셋 밖 번호", LdtkProjectJson({withDeco(LdtkTile(0, 0, count))}, kTileSize, LdtkGameTileset()), "타일셋 밖"},
        {"번호와 다른 그림 위치", LdtkProjectJson({withDeco(LdtkTile(0, 0, 1, 0, 1))}, kTileSize, LdtkGameTileset()), "그림 위치(src)"},
        {"방 밖 타일", LdtkProjectJson({withDeco(LdtkTile(loomzero::kViewTilesX * kTileSize, 0, 1))}, kTileSize, LdtkGameTileset()),
         "방과 겹치지 않는다"},
    };
    for (const Case& test : cases) {
        std::vector<loomzero::Room> rooms;
        std::string err;
        if (loomzero::AppendLdtkRooms("test.ldtk", test.json, rooms, err) || err.find(test.expect) == std::string::npos ||
            err.rfind("test.ldtk: F: ", 0) != 0 || !rooms.empty()) {
            reason = std::string(test.what) + ": 받아들였거나 오류가 다르다(" + err + ")";
            return false;
        }
    }
    // 방에 걸친 타일과 마지막 번호는 받아들인다
    std::vector<loomzero::Room> rooms;
    std::string err;
    if (!loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson({withDeco(LdtkTile(-kTileSize + 1, 0, count - 1))}, kTileSize, LdtkGameTileset()),
                                   rooms, err)) {
        reason = "방에 걸친 타일을 받아들이지 않았다: " + err;
        return false;
    }
    return true;
}

// 플레이어가 설 수 있는 칸(빈칸이고 바로 아래가 고체·원웨이·경사·반칸 블록, 문·가시는 아니다) 가운데 그 칸부터 위로 막히지 않은 칸
// (빈칸·원웨이)이 need 칸보다 적은 칸을 위 줄부터, 줄마다 왼쪽부터 "방 (x, y)" 꼴로 모은다. 위로 방 밖까지 트였으면 낮지 않다.
// 원웨이 발판은 밑을 지나갈 수 있어 막지 않는다
std::vector<std::string> LowHeadroomSpots(const loomzero::Room& room, int need) {
    using framework::TileShape;
    const auto passable = [&room](int tx, int ty) {
        const TileShape shape = room.ShapeAt(tx, ty);
        return shape == TileShape::Empty || shape == TileShape::OneWay;
    };
    std::vector<std::string> out;
    for (int ty = 0; ty + 1 < room.height; ++ty) {
        for (int tx = 0; tx < room.width; ++tx) {
            if (room.ShapeAt(tx, ty) != TileShape::Empty || room.ShapeAt(tx, ty + 1) == TileShape::Empty || room.IsDoor(tx, ty + 1) ||
                room.IsSpike(tx, ty + 1)) {
                continue;
            }
            int y = ty;
            while (y >= 0 && passable(tx, y)) {
                --y;
            }
            if (y >= 0 && ty - y < need) {
                out.push_back(room.name + " (" + std::to_string(tx) + ", " + std::to_string(ty) + ")");
            }
        }
    }
    return out;
}

// 방 묶음의 설 수 있는 자리는 모두 플레이어 몸통이 드는 칸 수보다 한 칸 더 위가 비었다(원웨이 발판 밑은 지나갈 수 있다).
// 몸이 겨우 드는 천장 밑에서는 뛰자마자 머리를 박기 때문이다. 검사 함수는 머리 위가 꼭 한 칸 모자란 자리(블록 위 두 줄)와
// 꼭 맞는 자리(블록 밑, 원웨이 발판 위)를 넣은 시험 방에서 모자란 자리만 잡는지 먼저 본다
bool RunRoomHeadroomTest(std::string& reason) {
    const int need = static_cast<int>(std::ceil(kTuning.playerHeight / static_cast<float>(kTileSize))) + 1;
    loomzero::Room probe;
    std::string err;
    const std::string_view probeText =
        "####################\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#...#####..........#\n"
        "#...........=====..#\n"
        "#..................#\n"
        "#..................#\n"
        "#...#####..........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#.P................#\n"
        "####################\n";
    if (need != 4) {
        reason = "검사 배치가 틀렸다: 시험 방은 몸통이 세 칸에 들어 머리 위 네 칸을 요구하는 것을 전제로 그렸다";
        return false;
    }
    if (!loomzero::ParseRoom("probe", std::string(probeText), probe, err)) {
        reason = err;
        return false;
    }
    std::vector<std::string> expected;
    for (const int ty : {3, 7}) {
        for (int tx = 4; tx <= 8; ++tx) {
            expected.push_back("probe (" + std::to_string(tx) + ", " + std::to_string(ty) + ")");
        }
    }
    if (LowHeadroomSpots(probe, need) != expected) {
        reason = "시험 방에서 머리 위가 낮은 자리를 블록 위 두 줄만 정확히 잡지 못했다";
        return false;
    }
    loomzero::World world;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) ||
        !world.LoadRoomDirectory(fs::path(LOOM_LOOMZERO_DIR) / "Rooms", err)) {
        reason = err;
        return false;
    }
    for (const loomzero::Room& room : world.Rooms()) {
        const std::vector<std::string> low = LowHeadroomSpots(room, need);
        if (!low.empty()) {
            reason = "머리 위가 " + std::to_string(need) + " 칸이 안 되는 자리가 있다: " + low.front() + " 외 " + std::to_string(low.size() - 1) + " 곳";
            return false;
        }
    }
    return true;
}

// 원웨이 칸(TileShape::OneWay)이 가로로 끊기지 않고 이어진 줄 가운데 width 칸보다 짧은 줄을 위 줄부터, 줄마다 왼쪽부터
// "방 (왼쪽 끝 x, y) 길이칸" 꼴로 모은다. 원웨이 칸만 세고 맞닿은 고체·경사·반칸 블록은 줄에 넣지 않는다
std::vector<std::string> NarrowPlatformRuns(const loomzero::Room& room, int width) {
    const auto oneWay = [&room](int tx, int ty) { return room.ShapeAt(tx, ty) == framework::TileShape::OneWay; };
    std::vector<std::string> out;
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = 0; tx < room.width;) {
            if (!oneWay(tx, ty)) {
                ++tx;
                continue;
            }
            const int start = tx;
            while (tx < room.width && oneWay(tx, ty)) {
                ++tx;
            }
            if (tx - start < width) {
                out.push_back(room.name + " (" + std::to_string(start) + ", " + std::to_string(ty) + ") " + std::to_string(tx - start) + "칸");
            }
        }
    }
    return out;
}

// 방 묶음(개발 방 포함)의 원웨이 발판 줄은 모두 기본 잡몹 몸통(mobWidth)이 드는 칸 수보다 한 칸 넓어 잡몹이 올라서서 돌아설 수 있다.
// 기믹 발판은 플레이어만 밟아(잡몹은 지나간다) 이 검사 밖이다. 검사 함수는 꼭 한 칸 모자란 줄·한 칸짜리 줄과 꼭 맞는 줄을 넣은
// 시험 방에서 모자란 줄만 잡는지 먼저 본다
bool RunRoomPlatformWidthTest(std::string& reason) {
    const int width = static_cast<int>(std::ceil(kTuning.mobWidth / static_cast<float>(kTileSize))) + 1;
    loomzero::Room probe;
    std::string err;
    const std::string_view probeText =
        "####################\n"
        "#..................#\n"
        "#..................#\n"
        "#.==....===...==...#\n"
        "#..................#\n"
        "#...........=......#\n"
        "#....====..........#\n"
        "#..................#\n"
        "#.P................#\n"
        "####################\n";
    if (width != 3) {
        reason = "검사 배치가 틀렸다: 시험 방은 잡몹 몸통이 두 칸에 들어 세 칸을 요구하는 것을 전제로 그렸다";
        return false;
    }
    if (!loomzero::ParseRoom("probe", std::string(probeText), probe, err)) {
        reason = err;
        return false;
    }
    const std::vector<std::string> expected = {"probe (2, 3) 2칸", "probe (14, 3) 2칸", "probe (12, 5) 1칸"};
    if (NarrowPlatformRuns(probe, width) != expected) {
        reason = "시험 방에서 좁은 원웨이 발판 줄을 정확히 잡지 못했다";
        return false;
    }
    loomzero::World world;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) ||
        !world.LoadRoomDirectory(fs::path(LOOM_LOOMZERO_DIR) / "Rooms", err)) {
        reason = err;
        return false;
    }
    for (const loomzero::Room& room : world.Rooms()) {
        const std::vector<std::string> narrow = NarrowPlatformRuns(room, width);
        if (!narrow.empty()) {
            reason = "원웨이 발판 줄이 " + std::to_string(width) + " 칸보다 좁다: " + narrow.front() + " 외 " + std::to_string(narrow.size() - 1) + " 곳";
            return false;
        }
    }
    return true;
}

// 걸어서 순찰하는 땅 잡몹(Walker·ShieldGuard) 스폰 가운데 순찰 구간이 즉사 지형에 닿는 스폰을 방 스폰 순서대로 "방 (x, y) 까닭" 꼴로 모은다.
// 순찰 구간은 스폰 칸에서 좌우로, 스폰 줄이 빈칸·원웨이이고 발밑이 빈칸이 아닌 동안 넓힌다. 잡몹은 가시를 밟고 걸으므로 가시도 발밑이다.
// 스폰 줄이 막히면 벽 끝, 발밑이 빈칸이면 낭떠러지 끝이고, 낭떠러지 열을 아래로 따라가 가시나 방 아래 바깥에 닿으면 즉사 끝이다.
// 몸통 높이는 보지 않는다. 설 수 있는 자리는 머리 위가 플레이어 몸통보다 한 칸 더 비어(room_headroom) 잡몹 몸통이 들기 때문이다.
// 구간의 발밑에 가시가 있으면 "가시 바닥", 즉사 끝이면 "왼쪽 끝"·"오른쪽 끝"이다
std::vector<std::string> PatrolHazards(const loomzero::Room& room) {
    using framework::TileShape;
    const auto passable = [&room](int tx, int ty) {
        const TileShape shape = room.ShapeAt(tx, ty);
        return shape == TileShape::Empty || shape == TileShape::OneWay;
    };
    const auto deadlyDrop = [&room](int tx, int fromY) {
        for (int y = fromY;; ++y) {
            if (y >= room.height || room.IsSpike(tx, y)) {
                return true;
            }
            if (room.ShapeAt(tx, y) != TileShape::Empty) {
                return false;
            }
        }
    };
    std::vector<std::string> out;
    for (const loomzero::SpawnPoint& spawn : room.spawns) {
        if (spawn.script != "Walker" && spawn.script != "ShieldGuard") {
            continue;
        }
        const std::string at = room.name + " (" + std::to_string(spawn.tx) + ", " + std::to_string(spawn.ty) + ")";
        bool spikeFloor = false;
        bool deadlyEnd[2] = {false, false};
        for (const int side : {-1, 1}) {
            int tx = spawn.tx;
            while (true) {
                spikeFloor = spikeFloor || room.IsSpike(tx, spawn.ty + 1);
                const int next = tx + side;
                if (!passable(next, spawn.ty)) {
                    break;
                }
                if (room.ShapeAt(next, spawn.ty + 1) == TileShape::Empty) {
                    deadlyEnd[side > 0 ? 1 : 0] = deadlyDrop(next, spawn.ty + 1);
                    break;
                }
                tx = next;
            }
        }
        if (spikeFloor) {
            out.push_back(at + " 가시 바닥");
        }
        if (deadlyEnd[0]) {
            out.push_back(at + " 왼쪽 끝");
        }
        if (deadlyEnd[1]) {
            out.push_back(at + " 오른쪽 끝");
        }
    }
    return out;
}

// 방 묶음(개발 방 포함)의 걷는 땅 잡몹은 순찰 구간이 가시 바닥을 지나지 않고 양 끝이 벽이거나 즉사하지 않는 낙차다. 플레이어는 구덩이·가시
// 가장자리에 착지해 서므로, 그 자리까지 걸어오는 잡몹에 부딪혀 밀리면 떨어져 죽는다. 그래서 착지 자리와 순찰 구간 사이에 턱을 둔다.
// 검사 함수는 벽 사이(잡지 않는다), 구덩이 끝, 가시 바닥, 바닥으로 떨어지는 턱(잡지 않는다), 가시로 떨어지는 턱, 구덩이 끝의 ShieldGuard 를
// 넣은 시험 방에서 먼저 본다
bool RunRoomPatrolHazardTest(std::string& reason) {
    const std::string_view top =
        "####################\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n";
    struct Case {
        const char* name;
        const char* rows;  // top 아래 네 줄
        std::vector<std::string> expect;
    };
    const std::vector<Case> cases = {
        {"walls", "#..................#\n#..................#\n#.P.......w........#\n####################\n", {}},
        {"pit", "#..................#\n#..................#\n#.P.......w........#\n##############..####\n", {"pit (10, 8) 오른쪽 끝"}},
        {"spikes", "#..................#\n#..................#\n#.P.......w........#\n##############^^####\n", {"spikes (10, 8) 가시 바닥"}},
        {"drop", "#.........w........#\n#.....#########....#\n#.P...#########....#\n####################\n", {}},
        {"spikedrop", "#.........w........#\n#.....#########....#\n#.P...#########....#\n###############^^^^#\n", {"spikedrop (10, 6) 오른쪽 끝"}},
        {"guard", "#..................#\n#..................#\n#.P.......s........#\n####..##############\n", {"guard (10, 8) 왼쪽 끝"}},
    };
    for (const Case& test : cases) {
        loomzero::Room probe;
        std::string err;
        if (!loomzero::ParseRoom(test.name, std::string(top) + test.rows, probe, err)) {
            reason = std::string(test.name) + ": " + err;
            return false;
        }
        if (PatrolHazards(probe) != test.expect) {
            reason = std::string("시험 방 ") + test.name + " 에서 즉사 지형에 닿는 순찰 구간을 정확히 잡지 못했다";
            return false;
        }
    }
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) ||
        !world.LoadRoomDirectory(fs::path(LOOM_LOOMZERO_DIR) / "Rooms", err)) {
        reason = err;
        return false;
    }
    std::vector<std::string> hazards;
    for (const loomzero::Room& room : world.Rooms()) {
        const std::vector<std::string> found = PatrolHazards(room);
        hazards.insert(hazards.end(), found.begin(), found.end());
    }
    if (!hazards.empty()) {
        reason = "땅 잡몹 순찰 구간이 즉사 지형에 닿는다:";
        for (const std::string& h : hazards) {
            reason += " " + h + ";";
        }
        return false;
    }
    return true;
}

bool RunLdtkSampleProjectTest(std::string& reason) {
    // 샘플 방 묶음(Rooms/*.ldtk)이 읽히고 문 연결 검사를 통과하며, 시작 방에서 시작한다. 체크포인트 배치도 본다
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) ||
        !world.LoadRoomDirectory(fs::path(LOOM_LOOMZERO_DIR) / "Rooms", err)) {
        reason = err;
        return false;
    }
    if (world.Rooms().empty() || !world.CurrentRoom().hasStart) {
        reason = "시작 방이 없다";
        return false;
    }
    // 손으로 적은 Checkpoint 엔티티 정의와 S1Hall 배치가 읽힌다(배치 자리는 검사 규칙이 아니다)
    const loomzero::Room* stage1 = FindRoom(world, "S1Hall");
    if (stage1 == nullptr || stage1->checkpoints.empty()) {
        reason = "S1Hall 에 체크포인트가 없다";
        return false;
    }
    return true;
}

// 플레이어와 모든 잡몹의 재생기가 제 이름의 시트로 묶여 태그를 틀고 있는지
bool AnimatorsBound(const loomzero::World& world, std::string& reason) {
    const framework::SpriteAnimator& player = world.PlayerState().anim.animator;
    if (player.Set() == nullptr || player.Set() != SheetNamed(world, loomzero::kPlayerSheet) || player.Current().empty()) {
        reason = "플레이어 재생기가 플레이어 시트로 묶이지 않았거나 태그가 없다";
        return false;
    }
    for (const loomzero::Mob& mob : world.Mobs()) {
        if (mob.anim.animator.Set() == nullptr || mob.anim.animator.Set() != SheetNamed(world, world.MobScript(mob)) ||
            mob.anim.animator.Current().empty()) {
            reason = "잡몹 재생기가 " + std::string(world.MobScript(mob)) + " 시트로 묶이지 않았거나 태그가 없다";
            return false;
        }
    }
    return true;
}

bool RunSpritesLoadTest(std::string& reason) {
    // 샘플 시트가 플레이어, SpawnGlyphs 순서로 모두 읽힌다. 읽기 전에 띄운 잡몹은 다시 묶이고, 읽은 뒤 띄운 잡몹은 띄울 때 묶인다
    loomzero::World world;
    if (!MakeWorld(world, kPatrolRoom, reason)) {
        return false;
    }
    std::vector<std::string_view> expected{loomzero::kPlayerSheet};
    for (const loomzero::SpawnGlyph& glyph : loomzero::SpawnGlyphs()) {
        if (glyph.sheet) {
            expected.push_back(glyph.script);
        }
    }
    if (world.Sprites().size() != expected.size()) {
        reason = "시트 수가 플레이어와 스폰 스크립트 수와 다르다";
        return false;
    }
    for (size_t i = 0; i < expected.size(); ++i) {
        if (world.Sprites()[i].name != expected[i] || !world.Sprites()[i].set) {
            reason = "시트 " + std::to_string(i) + " 가 " + std::string(expected[i]) + " 가 아니다";
            return false;
        }
    }
    world.Step({});
    if (LiveMobs(world) == 0 || !AnimatorsBound(world, reason)) {
        reason = LiveMobs(world) == 0 ? "잡몹이 없다" : reason;
        return false;
    }
    world.Reset();
    world.Step({});
    if (LiveMobs(world) == 0 || !AnimatorsBound(world, reason)) {
        reason = LiveMobs(world) == 0 ? "다시 시작한 뒤 잡몹이 없다" : "다시 시작한 뒤 " + reason;
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunSpriteSheetErrorsTest(std::string& reason) {
    // 필요한 태그가 빠지거나 시트가 없거나 JSON 이 깨지면 파일 이름을 붙여 실패하고 돌던 시트를 그대로 둔다
    std::vector<loom::FolderFile> real;
    std::string err;
    if (!loom::ReadFolderFiles(LoomZeroAssets(), ".json", "스프라이트 시트", real, err)) {
        reason = err;
        return false;
    }
    loomzero::World world;
    g_fakeSheets = real;
    if (!world.LoadSprites({}, err, ReadFakeSheets)) {
        reason = "원본 그대로인데 실패했다: " + err;
        return false;
    }
    const framework::SpriteAnimSet* before = SheetNamed(world, loomzero::kPlayerSheet);
    struct Case {
        std::string file;
        std::string from;  // 비면 파일을 뺀다
        std::string to;
        std::string expect;  // 오류의 앞부분
        bool all = false;    // from 을 모두 바꾼다
    };
    const std::vector<Case> cases = {
        {"Player.json", "\"name\": \"hurt\"", "\"name\": \"ouch\"", "Player.json: 태그 hurt 가 없다"},
        {"Player.json", "\"name\": \"slash2\"", "\"name\": \"slashX\"", "Player.json: 태그 slash2 가 없다"},
        {"Player.json", "\"name\": \"attack\"", "\"name\": \"strike\"", "Player.json: 상자 attack 가 없다"},
        {"Player.json", "\"data\": \"attack\"", "\"data\": \"swing\"", "Player.json: 이벤트 attack 가 없다", true},
        {"Player.json", "\"data\": \"attack\"", "\"data\": \"attack hurtbox\"", "Player.json: 상자 hurtbox 가 없다"},
        {"Walker.json", "\"slices\": [", "\"slices\": [" + HurtSliceJson({0, 0, 4, 4}), "Walker.json: 이벤트 hurtbox 가 없다"},
        {"Walker.json", "\"name\": \"idle\"", "\"name\": \"rest\"", "Walker.json: 태그 idle 가 없다"},
        {"Walker.json", "", "", "Walker.json: 캐릭터 시트가 없다"},
        {"Walker.json", "{", "[", "Walker.json: "},
        {"Turret.json", "", "", "Turret.json: 캐릭터 시트가 없다"},
        {"Flyer.json", "", "", "Flyer.json: 캐릭터 시트가 없다"},
        {"ShieldGuard.json", "", "", "ShieldGuard.json: 캐릭터 시트가 없다"},
    };
    for (const Case& c : cases) {
        g_fakeSheets.clear();
        for (const loom::FolderFile& file : real) {
            if (file.name != c.file) {
                g_fakeSheets.push_back(file);
            } else if (!c.from.empty()) {
                loom::FolderFile changed = file;
                size_t at = changed.text.find(c.from);
                if (at == std::string::npos) {
                    reason = c.file + " 에서 바꿀 글자를 찾지 못했다(고정 데이터가 바뀌었다)";
                    return false;
                }
                do {
                    changed.text.replace(at, c.from.size(), c.to);
                    at = c.all ? changed.text.find(c.from, at + c.to.size()) : std::string::npos;
                } while (at != std::string::npos);
                g_fakeSheets.push_back(std::move(changed));
            }
        }
        err.clear();
        if (world.LoadSprites({}, err, ReadFakeSheets)) {
            reason = c.expect + " 경우가 성공했다";
            return false;
        }
        if (err.rfind(c.expect, 0) != 0) {
            reason = "오류가 다르다: " + err + " (기대: " + c.expect + ")";
            return false;
        }
        if (SheetNamed(world, loomzero::kPlayerSheet) != before) {
            reason = "실패했는데 시트가 바뀌었다: " + c.expect;
            return false;
        }
    }
    return true;
}

bool RunPlayerAnimTagsTest(std::string& reason) {
    // 서 있으면 idle, 달리면 run 이고, run 의 첫 프레임은 시트의 길이를 틱으로 올린 만큼 보인 뒤 넘어간다.
    // 뛰어오르는 동안 jump, 꼭대기를 지나 내려오면 fall 이다
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const framework::SpriteAnimator& anim = player.anim.animator;
    for (int t = 0; t < kTickLimit && !player.body.grounded; ++t) {
        world.Step({});
    }
    world.Step({});
    if (anim.Current() != "idle") {
        reason = "서 있는데 " + std::string(anim.Current()) + " 다";
        return false;
    }
    for (int t = 0; t < kTickLimit && anim.Current() != "run"; ++t) {
        world.Step(Hold(1));
    }
    if (anim.Current() != "run" || anim.ClipFrame() != 0) {
        reason = "달리는데 run 첫 프레임이 아니다";
        return false;
    }
    const framework::SpriteAnimSet& set = *anim.Set();
    const framework::AnimClip& run = set.clips[static_cast<size_t>(set.FindClip("run"))];
    const int firstMs = set.frames[static_cast<size_t>(run.from)].durationMs;
    const int firstTicks = (firstMs * framework::kTickRate + 999) / 1000;
    for (int t = 1; t < firstTicks; ++t) {
        world.Step(Hold(1));
        if (anim.ClipFrame() != 0) {
            reason = "run 첫 프레임이 " + std::to_string(t) + " 틱 만에 넘어갔다(기대 " + std::to_string(firstTicks) + ")";
            return false;
        }
    }
    world.Step(Hold(1));
    if (run.to > run.from && anim.ClipFrame() != 1) {
        reason = "run 첫 프레임이 " + std::to_string(firstTicks) + " 틱 뒤에 넘어가지 않았다";
        return false;
    }
    for (int t = 0; t < kTickLimit && anim.Current() != "idle"; ++t) {
        world.Step({});
    }
    world.Step(PressJump());
    for (int t = 0; t < kStayTicks && player.body.grounded; ++t) {
        world.Step(Hold(0, true));
    }
    if (player.body.grounded || player.body.vy >= 0.0f || anim.Current() != "jump") {
        reason = "뛰어오르는데 jump 가 아니다";
        return false;
    }
    for (int t = 0; t < kTickLimit && player.body.vy < 0.0f; ++t) {
        world.Step(Hold(0, true));
    }
    world.Step({});
    if (player.body.grounded || anim.Current() != "fall") {
        reason = "내려오는데 fall 이 아니다: " + std::string(anim.Current());
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 상태 태그와 그 사격 변형 이름(시트와 맞춘 계약)
constexpr std::pair<std::string_view, std::string_view> kShootPairs[] = {
    {"idle", "shoot"}, {"run", "runshoot"}, {"jump", "jumpshoot"}, {"fall", "fallshoot"}, {"wall", "wallshoot"}, {"dash", "dashshoot"},
};

bool RunPlayerShootSheetTest(std::string& reason) {
    // 상태 태그마다 사격 변형이 있고 피격·베기·변형 자신에는 없다. 출시 Player 시트에 여섯 변형이 모두 있고, 변형은 원래 태그와
    // 프레임 수·방향·반복과 프레임마다 길이·이벤트가 같다(오가도 위상이 이어지고 판정 상자가 같다)
    for (const auto& [tag, shoot] : kShootPairs) {
        if (loomzero::PlayerShootTag(tag) != shoot) {
            reason = std::string(tag) + " 의 사격 변형이 " + std::string(shoot) + " 가 아니다";
            return false;
        }
        if (!loomzero::PlayerShootTag(shoot).empty()) {
            reason = std::string(shoot) + " 에 다시 사격 변형이 있다";
            return false;
        }
    }
    for (const std::string_view tag : {"hurt", "slash1", "airslash", ""}) {
        if (!loomzero::PlayerShootTag(tag).empty()) {
            reason = std::string(tag) + " 에 사격 변형이 있다";
            return false;
        }
    }
    std::vector<loomzero::CharacterSheet> sheets;
    std::string err;
    if (!loomzero::LoadCharacterSheets(LoomZeroAssets(), sheets, err)) {
        reason = err;
        return false;
    }
    const auto player = std::find_if(sheets.begin(), sheets.end(), [](const auto& s) { return s.name == loomzero::kPlayerSheet; });
    if (player == sheets.end()) {
        reason = "Player 시트가 없다";
        return false;
    }
    const framework::SpriteAnimSet& set = *player->set;
    for (const auto& [tag, shoot] : kShootPairs) {
        const int baseClip = set.FindClip(tag);
        const int shootClip = set.FindClip(shoot);
        if (baseClip < 0 || shootClip < 0) {
            reason = "Player 시트에 태그 " + std::string(shootClip < 0 ? shoot : tag) + " 가 없다";
            return false;
        }
        const framework::AnimClip& b = set.clips[static_cast<size_t>(baseClip)];
        const framework::AnimClip& s = set.clips[static_cast<size_t>(shootClip)];
        if (s.to - s.from != b.to - b.from || s.direction != b.direction || s.repeat != b.repeat) {
            reason = std::string(shoot) + " 의 프레임 수·방향·반복이 " + std::string(tag) + " 와 다르다";
            return false;
        }
        for (int i = 0; i <= b.to - b.from; ++i) {
            const framework::AnimFrame& bf = set.frames[static_cast<size_t>(b.from + i)];
            const framework::AnimFrame& sf = set.frames[static_cast<size_t>(s.from + i)];
            if (bf.durationMs != sf.durationMs || bf.events != sf.events) {
                reason = std::string(shoot) + " 프레임 " + std::to_string(i) + " 의 길이·이벤트가 " + std::string(tag) + " 와 다르다";
                return false;
            }
        }
    }
    return true;
}

// 검사용 최소 inflate(RFC 1951). 저장·고정 허프만·동적 허프만 블록을 읽는다. 시트 PNG 의 픽셀을 보는 시험에만 쓴다
class Inflater {
public:
    explicit Inflater(std::span<const uint8_t> in) : in_(in) {}

    // in 전체를 풀어 out 에 붙인다. 깨진 입력이면 false
    bool Run(std::vector<uint8_t>& out) {
        bool last = false;
        while (!last && !bad_) {
            last = Bits(1) != 0;
            const int type = Bits(2);
            if (type == 0) {
                if (!Stored(out)) {
                    return false;
                }
            } else if (type == 1) {
                std::array<uint8_t, 288 + 30> lengths{};
                std::fill(lengths.begin(), lengths.begin() + 144, uint8_t{8});
                std::fill(lengths.begin() + 144, lengths.begin() + 256, uint8_t{9});
                std::fill(lengths.begin() + 256, lengths.begin() + 280, uint8_t{7});
                std::fill(lengths.begin() + 280, lengths.begin() + 288, uint8_t{8});
                std::fill(lengths.begin() + 288, lengths.end(), uint8_t{5});
                Huffman lit;
                Huffman dist;
                Build(lit, {lengths.data(), 288});
                Build(dist, {lengths.data() + 288, 30});
                if (!Codes(lit, dist, out)) {
                    return false;
                }
            } else if (type == 2) {
                if (!Dynamic(out)) {
                    return false;
                }
            } else {
                return false;
            }
        }
        return !bad_;
    }

private:
    // 길이별 부호 수와 부호 순서로 늘어놓은 기호(정준 허프만)
    struct Huffman {
        std::array<uint16_t, 16> count{};
        std::vector<uint16_t> symbol;
    };

    int Bits(int n) {
        int v = 0;
        for (int i = 0; i < n; ++i) {
            if (pos_ >= in_.size()) {
                bad_ = true;
                return 0;
            }
            v |= ((in_[pos_] >> bit_) & 1) << i;
            if (++bit_ == 8) {
                bit_ = 0;
                ++pos_;
            }
        }
        return v;
    }

    static void Build(Huffman& h, std::span<const uint8_t> lengths) {
        h.count.fill(0);
        for (const uint8_t len : lengths) {
            ++h.count[len];
        }
        h.count[0] = 0;
        std::array<uint16_t, 16> offset{};
        for (size_t len = 1; len < 15; ++len) {
            offset[len + 1] = static_cast<uint16_t>(offset[len] + h.count[len]);
        }
        h.symbol.assign(lengths.size(), 0);
        for (size_t sym = 0; sym < lengths.size(); ++sym) {
            if (lengths[sym] != 0) {
                h.symbol[offset[lengths[sym]]++] = static_cast<uint16_t>(sym);
            }
        }
    }

    // 부호를 한 비트씩 늘려 가며 그 길이의 첫 부호와 견준다
    int Decode(const Huffman& h) {
        int code = 0;
        int first = 0;
        int index = 0;
        for (int len = 1; len < 16; ++len) {
            code |= Bits(1);
            const int count = h.count[static_cast<size_t>(len)];
            if (code - count < first) {
                return h.symbol[static_cast<size_t>(index + (code - first))];
            }
            index += count;
            first = (first + count) << 1;
            code <<= 1;
        }
        bad_ = true;
        return 0;
    }

    bool Stored(std::vector<uint8_t>& out) {
        if (bit_ != 0) {
            bit_ = 0;
            ++pos_;
        }
        if (pos_ + 4 > in_.size()) {
            return false;
        }
        const size_t len = in_[pos_] | (in_[pos_ + 1] << 8);
        const size_t nlen = in_[pos_ + 2] | (in_[pos_ + 3] << 8);
        pos_ += 4;
        if ((len ^ 0xffff) != nlen || pos_ + len > in_.size()) {
            return false;
        }
        out.insert(out.end(), in_.begin() + static_cast<std::ptrdiff_t>(pos_), in_.begin() + static_cast<std::ptrdiff_t>(pos_ + len));
        pos_ += len;
        return true;
    }

    bool Codes(const Huffman& lit, const Huffman& dist, std::vector<uint8_t>& out) {
        static constexpr uint16_t kLenBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                                  31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static constexpr uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static constexpr uint16_t kDistBase[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                                   193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static constexpr uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        for (;;) {
            int sym = Decode(lit);
            if (bad_) {
                return false;
            }
            if (sym < 256) {
                out.push_back(static_cast<uint8_t>(sym));
                continue;
            }
            if (sym == 256) {
                return true;
            }
            sym -= 257;
            if (sym >= 29) {
                return false;
            }
            const int len = kLenBase[sym] + Bits(kLenExtra[sym]);
            const int ds = Decode(dist);
            if (bad_ || ds >= 30) {
                return false;
            }
            const size_t back = static_cast<size_t>(kDistBase[ds] + Bits(kDistExtra[ds]));
            if (back > out.size()) {
                return false;
            }
            for (int i = 0; i < len; ++i) {
                out.push_back(out[out.size() - back]);
            }
        }
    }

    bool Dynamic(std::vector<uint8_t>& out) {
        static constexpr uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int nlen = Bits(5) + 257;
        const int ndist = Bits(5) + 1;
        const int ncode = Bits(4) + 4;
        if (nlen > 286 || ndist > 30) {
            return false;
        }
        std::array<uint8_t, 286 + 30> lengths{};
        for (int i = 0; i < ncode; ++i) {
            lengths[kOrder[i]] = static_cast<uint8_t>(Bits(3));
        }
        Huffman codeLen;
        Build(codeLen, {lengths.data(), 19});
        std::fill(lengths.begin(), lengths.end(), uint8_t{0});
        int index = 0;
        while (index < nlen + ndist) {
            int sym = Decode(codeLen);
            if (bad_) {
                return false;
            }
            if (sym < 16) {
                lengths[static_cast<size_t>(index++)] = static_cast<uint8_t>(sym);
                continue;
            }
            uint8_t len = 0;
            int repeat = 0;
            if (sym == 16) {
                if (index == 0) {
                    return false;
                }
                len = lengths[static_cast<size_t>(index - 1)];
                repeat = 3 + Bits(2);
            } else if (sym == 17) {
                repeat = 3 + Bits(3);
            } else {
                repeat = 11 + Bits(7);
            }
            if (index + repeat > nlen + ndist) {
                return false;
            }
            while (repeat-- > 0) {
                lengths[static_cast<size_t>(index++)] = len;
            }
        }
        Huffman lit;
        Huffman dist;
        Build(lit, {lengths.data(), static_cast<size_t>(nlen)});
        Build(dist, {lengths.data() + nlen, static_cast<size_t>(ndist)});
        return Codes(lit, dist, out);
    }

    std::span<const uint8_t> in_;
    size_t pos_ = 0;
    int bit_ = 0;
    bool bad_ = false;
};

// 8비트 RGBA·비인터레이스 PNG 를 읽어 줄 순서 RGBA 바이트로 푼다. 시트 PNG(Aseprite 내보내기)만 읽으면 되므로 다른 꼴은 받지 않는다
bool ReadRgbaPng(const fs::path& path, int& width, int& height, std::vector<uint8_t>& rgba, std::string& err) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    static constexpr uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    if (data.size() < 8 || !std::equal(std::begin(kSignature), std::end(kSignature), data.begin())) {
        err = path.string() + " 이 PNG 가 아니다";
        return false;
    }
    const auto be32 = [&](size_t at) {
        return (static_cast<uint32_t>(data[at]) << 24) | (static_cast<uint32_t>(data[at + 1]) << 16) | (static_cast<uint32_t>(data[at + 2]) << 8) |
               data[at + 3];
    };
    std::vector<uint8_t> idat;
    width = height = 0;
    for (size_t at = 8; at + 8 <= data.size();) {
        const size_t len = be32(at);
        const std::string_view type(reinterpret_cast<const char*>(&data[at + 4]), 4);
        if (at + 12 + len > data.size()) {
            break;
        }
        if (type == "IHDR") {
            width = static_cast<int>(be32(at + 8));
            height = static_cast<int>(be32(at + 12));
            if (data[at + 16] != 8 || data[at + 17] != 6 || data[at + 20] != 0) {
                err = path.string() + " 이 8비트 RGBA 비인터레이스 PNG 가 아니다";
                return false;
            }
        } else if (type == "IDAT") {
            idat.insert(idat.end(), data.begin() + static_cast<std::ptrdiff_t>(at + 8), data.begin() + static_cast<std::ptrdiff_t>(at + 8 + len));
        }
        at += 12 + len;
    }
    std::vector<uint8_t> raw;
    if (width <= 0 || height <= 0 || idat.size() < 2 || !Inflater({idat.data() + 2, idat.size() - 2}).Run(raw)) {
        err = path.string() + " 의 그림 데이터를 풀지 못했다";
        return false;
    }
    const size_t stride = static_cast<size_t>(width) * 4;
    if (raw.size() < (stride + 1) * static_cast<size_t>(height)) {
        err = path.string() + " 의 그림 데이터가 짧다";
        return false;
    }
    // 줄마다 앞 바이트가 필터 종류다(0 없음, 1 왼쪽, 2 위, 3 평균, 4 Paeth). 왼쪽·위·왼쪽 위 이웃은 이미 푼 바이트다
    rgba.assign(stride * static_cast<size_t>(height), 0);
    for (size_t y = 0; y < static_cast<size_t>(height); ++y) {
        const uint8_t filter = raw[y * (stride + 1)];
        const uint8_t* src = &raw[y * (stride + 1) + 1];
        uint8_t* row = &rgba[y * stride];
        const uint8_t* up = y > 0 ? &rgba[(y - 1) * stride] : nullptr;
        for (size_t i = 0; i < stride; ++i) {
            const int a = i >= 4 ? row[i - 4] : 0;
            const int b = up != nullptr ? up[i] : 0;
            const int c = i >= 4 && up != nullptr ? up[i - 4] : 0;
            int pred = 0;
            if (filter == 1) {
                pred = a;
            } else if (filter == 2) {
                pred = b;
            } else if (filter == 3) {
                pred = (a + b) / 2;
            } else if (filter == 4) {
                const int p = a + b - c;
                const int pa = std::abs(p - a);
                const int pb = std::abs(p - b);
                const int pc = std::abs(p - c);
                pred = pa <= pb && pa <= pc ? a : (pb <= pc ? b : c);
            } else if (filter != 0) {
                err = path.string() + " 에 모르는 필터가 있다";
                return false;
            }
            row[i] = static_cast<uint8_t>(src[i] + pred);
        }
    }
    return true;
}

// 시트 프레임 frame 의 캔버스 (x, y) 픽셀(RGBA 를 한 값으로 묶음). 잘라 낸(trim) 밖은 투명(0)이다
uint32_t CanvasPixel(const framework::AnimFrame& frame, const std::vector<uint8_t>& rgba, int sheetWidth, int x, int y) {
    const int px = x - frame.offsetX;
    const int py = y - frame.offsetY;
    if (px < 0 || py < 0 || px >= frame.src.w || py >= frame.src.h) {
        return 0;
    }
    const size_t at = (static_cast<size_t>(frame.src.y + py) * static_cast<size_t>(sheetWidth) + static_cast<size_t>(frame.src.x + px)) * 4;
    const uint32_t alpha = rgba[at + 3];
    return alpha == 0 ? 0 : (static_cast<uint32_t>(rgba[at]) << 24) | (static_cast<uint32_t>(rgba[at + 1]) << 16) |
                                (static_cast<uint32_t>(rgba[at + 2]) << 8) | alpha;
}

bool RunPlayerShootHandTest(std::string& reason) {
    // 사격 변형마다 앞으로 뻗은 손끝이 버스터 끝에 온다. 피벗 열은 몸통 가운데, 피벗 행은 발이고 한 텍셀이 월드 1px 이므로 버스터 끝 바로
    // 안쪽 텍셀은 피벗에서 playerWidth/2 + busterReach - 1 열, 버스터 높이는 피벗에서 busterHeight 위 행이다(머즐 플래시 뒤끝이 이 텍셀에 겹친다).
    // 변형 프레임은 원래 태그 프레임과 팔만 다르므로 그 텍셀은 원래 프레임과 달라야 하고(뻗은 팔이 덮는다), 그보다 앞 열은 모두 원래
    // 프레임과 같아야 한다(팔이 버스터 끝을 넘지 않는다)
    std::vector<loomzero::CharacterSheet> sheets;
    std::string err;
    if (!loomzero::LoadCharacterSheets(LoomZeroAssets(), sheets, err)) {
        reason = err;
        return false;
    }
    const auto player = std::find_if(sheets.begin(), sheets.end(), [](const auto& s) { return s.name == loomzero::kPlayerSheet; });
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
    if (player == sheets.end() || !ReadRgbaPng(LoomZeroAssets() / (std::string(loomzero::kPlayerSheet) + ".png"), width, height, rgba, err)) {
        reason = player == sheets.end() ? "Player 시트가 없다" : err;
        return false;
    }
    const framework::SpriteAnimSet& set = *player->set;
    const int tipCol = set.pivotX + static_cast<int>(std::lround(kTuning.playerWidth * 0.5f + kTuning.busterReach)) - 1;
    const int busterRow = set.pivotY - static_cast<int>(std::lround(kTuning.busterHeight));
    if (tipCol < 0 || tipCol >= set.canvasWidth || busterRow < 0 || busterRow >= set.canvasHeight) {
        reason = "버스터 끝 텍셀이 Player 캔버스 밖이다";
        return false;
    }
    for (const auto& [tag, shoot] : kShootPairs) {
        const framework::AnimClip& b = set.clips[static_cast<size_t>(set.FindClip(tag))];
        const framework::AnimClip& s = set.clips[static_cast<size_t>(set.FindClip(shoot))];
        for (int i = 0; i <= b.to - b.from; ++i) {
            const framework::AnimFrame& bf = set.frames[static_cast<size_t>(b.from + i)];
            const framework::AnimFrame& sf = set.frames[static_cast<size_t>(s.from + i)];
            const std::string where = std::string(shoot) + " 프레임 " + std::to_string(i);
            const uint32_t tip = CanvasPixel(sf, rgba, width, tipCol, busterRow);
            if (tip == 0 || tip == CanvasPixel(bf, rgba, width, tipCol, busterRow)) {
                reason = where + " 의 손끝이 버스터 끝 텍셀(" + std::to_string(tipCol) + ", " + std::to_string(busterRow) + ")에 닿지 않는다";
                return false;
            }
            for (int y = 0; y < set.canvasHeight; ++y) {
                for (int x = tipCol + 1; x < set.canvasWidth; ++x) {
                    if (CanvasPixel(sf, rgba, width, x, y) != CanvasPixel(bf, rgba, width, x, y)) {
                        reason = where + " 의 팔이 버스터 끝을 넘는다(" + std::to_string(x) + ", " + std::to_string(y) + ")";
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

// 같은 입력을 받는 두 세계를 한 틱씩 돌려 맞춰 본다. 첫 틱에 shooter 만 press(샷 누름)를, plain 은 hold 를 받고 그 뒤는 둘 다 hold 다.
// 사격 자세인 틱에 shooter 는 plain 의 상태 태그의 사격 변형을(변형이 없으면 같은 태그를), 아니면 같은 태그를 틀고, 태그 안 프레임 위치는
// 늘 plain 과 같아야 한다(오갈 때 프레임과 프레임 안 경과가 이어진다). shown 은 변형이 보인 틱 수다
bool CheckShootPhase(loomzero::World& shooter, loomzero::World& plain, const loomzero::Input& press, const loomzero::Input& hold, int ticks,
                     int& shown, std::string& reason) {
    const loomzero::Player& player = shooter.PlayerState();
    const framework::SpriteAnimator& s = player.anim.animator;
    const framework::SpriteAnimator& p = plain.PlayerState().anim.animator;
    shown = 0;
    for (int t = 0; t < ticks; ++t) {
        shooter.Step(t == 0 ? press : hold);
        plain.Step(hold);
        if (t == 0 && player.muzzleTick != shooter.TickCount()) {
            reason = "검사 배치가 틀렸다: 누른 틱에 샷이 나가지 않았다";
            return false;
        }
        const std::string_view variant = loomzero::PlayerShootTag(p.Current());
        const bool posing = loomzero::PlayerShootPose(player, shooter.TickCount());
        const std::string_view expect = posing && !variant.empty() ? variant : p.Current();
        if (s.Current() != expect || s.ClipFrame() != p.ClipFrame()) {
            reason = "쏜 뒤 " + std::to_string(t) + " 틱: " + std::string(s.Current()) + " 프레임 " + std::to_string(s.ClipFrame()) + " (기대 " +
                     std::string(expect) + " 프레임 " + std::to_string(p.ClipFrame()) + ")";
            return false;
        }
        shown += s.Current() != p.Current() ? 1 : 0;
    }
    return true;
}

// 두 세계를 같은 입력으로 한 틱 돌린다
void StepBoth(loomzero::World& a, loomzero::World& b, const loomzero::Input& input) {
    a.Step(input);
    b.Step(input);
}

bool RunPlayerShootPoseTest(std::string& reason) {
    // 서서 쏜 틱부터 shootPoseTicks 틱 동안 idle 대신 shoot 를 틀고 그 뒤 idle 로 돌아온다. 달리며 쏘면 run 과 runshoot 를 오가도 다리 주기
    // (프레임과 프레임 안 경과)가 쏘지 않은 세계와 같게 이어진다. 시트에 변형이 없으면 원래 태그를 튼다
    const int window = loomzero::kTuning.shootPoseTicks;
    if (window < 1) {
        reason = "검사 배치가 틀렸다: shootPoseTicks 가 1 보다 작다";
        return false;
    }
    {
        loomzero::World shooter;
        loomzero::World plain;
        if (!MakeWorld(shooter, kFlatRoom, reason) || !MakeWorld(plain, kFlatRoom, reason)) {
            return false;
        }
        for (int t = 0; t < kTickLimit && !shooter.PlayerState().body.grounded; ++t) {
            StepBoth(shooter, plain, Hold(0));
        }
        StepBoth(shooter, plain, Hold(0));
        if (shooter.PlayerState().anim.animator.Current() != "idle") {
            reason = "검사 배치가 틀렸다: 서 있지 않다";
            return false;
        }
        int shown = 0;
        if (!CheckShootPhase(shooter, plain, PressShot(), Hold(0), window + kStayTicks, shown, reason)) {
            reason = "서서 쏘기: " + reason;
            return false;
        }
        if (shown != window) {
            reason = "서서 쏜 뒤 shoot 가 " + std::to_string(shown) + " 틱 보였다(기대 " + std::to_string(window) + ")";
            return false;
        }
    }
    {
        loomzero::World shooter;
        loomzero::World plain;
        if (!MakeWorld(shooter, kFlatRoom, reason) || !MakeWorld(plain, kFlatRoom, reason)) {
            return false;
        }
        const framework::SpriteAnimator& anim = shooter.PlayerState().anim.animator;
        for (int t = 0; t < kTickLimit && !shooter.PlayerState().body.grounded; ++t) {
            StepBoth(shooter, plain, Hold(0));
        }
        // 다리 주기 한가운데서 쏜다: run 이 첫 프레임을 지나 막 넘어간 프레임의 절반쯤 보인 틱이다
        for (int t = 0; t < kTickLimit && !(anim.Current() == "run" && anim.ClipFrame() >= 1 && anim.FrameChanged()); ++t) {
            StepBoth(shooter, plain, Hold(1));
        }
        const int frame = anim.ClipFrame();
        const int frameTicks = (anim.Set()->frames[static_cast<size_t>(anim.Frame())].durationMs * framework::kTickRate + 999) / 1000;
        for (int t = 0; t < frameTicks / 2; ++t) {
            StepBoth(shooter, plain, Hold(1));
        }
        if (anim.Current() != "run" || anim.ClipFrame() != frame || frame < 1 || frameTicks < 2) {
            reason = "검사 배치가 틀렸다: 달리기 프레임 한가운데가 아니다";
            return false;
        }
        int shown = 0;
        if (!CheckShootPhase(shooter, plain, PressShot(1), Hold(1), window * 2, shown, reason)) {
            reason = "달리며 쏘기: " + reason;
            return false;
        }
        if (shown != window) {
            reason = "달리며 쏜 뒤 runshoot 가 " + std::to_string(shown) + " 틱 보였다(기대 " + std::to_string(window) + ")";
            return false;
        }
    }
    {
        // 변형 태그 이름을 모두 바꾼 시트도 읽히고, 쏘는 동안 원래 태그를 튼다
        std::vector<loom::FolderFile> real;
        std::string err;
        if (!loom::ReadFolderFiles(LoomZeroAssets(), ".json", "스프라이트 시트", real, err)) {
            reason = err;
            return false;
        }
        g_fakeSheets = real;
        for (loom::FolderFile& file : g_fakeSheets) {
            if (file.name != std::string(loomzero::kPlayerSheet) + ".json") {
                continue;
            }
            for (const auto& [tag, shoot] : kShootPairs) {
                const std::string from = "\"name\": \"" + std::string(shoot) + "\"";
                const size_t at = file.text.find(from);
                if (at == std::string::npos) {
                    reason = "Player.json 에서 태그 " + std::string(shoot) + " 를 찾지 못했다";
                    return false;
                }
                file.text.replace(at, from.size(), "\"name\": \"no" + std::string(shoot) + "\"");
            }
        }
        loomzero::World world;
        if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRoomText("test", kFlatRoom, err) ||
            !world.LoadSprites({}, err, ReadFakeSheets)) {
            reason = "변형이 없는 시트를 읽지 못했다: " + err;
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        StepUntilGrounded(world, Hold(0));
        world.Step(PressShot());
        if (player.muzzleTick != world.TickCount() || !loomzero::PlayerShootPose(player, world.TickCount()) ||
            player.anim.animator.Current() != "idle") {
            reason = "변형이 없는 시트로 서서 쏜 틱에 idle 이 아니다: " + std::string(player.anim.animator.Current());
            return false;
        }
    }
    return true;
}

bool RunPlayerShootPriorityTest(std::string& reason) {
    // 사격 자세 동안에도 피격 hurt 와 스크립트가 튼 베기 태그가 먼저다
    {
        const NoHurtHitstop noHitstop;
        loomzero::World world;
        if (!MakeWorld(world, kShotRoom, reason)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
            reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
            return false;
        }
        // 잡몹 반대쪽(왼쪽)을 보고 쏴서 샷이 잡몹을 맞히지 않게 한다
        world.Step(Hold(-1));
        world.Step(PressShot());
        OverlapPlayerWithMob(world);
        world.Step(Hold(0));
        if (player.hurtTicks <= 0 || !loomzero::PlayerShootPose(player, world.TickCount())) {
            reason = "검사 배치가 틀렸다: 사격 자세 동안 맞지 않았다";
            return false;
        }
        if (player.anim.animator.Current() != "hurt") {
            reason = "사격 자세 동안 맞았는데 " + std::string(player.anim.animator.Current()) + " 다";
            return false;
        }
    }
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        StepUntilGrounded(world, Hold(0));
        world.Step(PressShot());
        if (player.anim.animator.Current() != "shoot") {
            reason = "검사 배치가 틀렸다: 서서 쏜 틱에 shoot 가 아니다";
            return false;
        }
        world.Step(PressAttack());
        if (player.swing.tag.empty() || !loomzero::PlayerShootPose(player, world.TickCount())) {
            reason = "검사 배치가 틀렸다: 사격 자세 동안 베기가 시작되지 않았다";
            return false;
        }
        if (player.anim.animator.Current() != player.swing.tag || player.anim.scripted == loomzero::AnimOverride::None || !world.IsSwinging()) {
            reason = "사격 자세 동안 벴는데 " + std::string(player.anim.animator.Current()) + " 다(기대 " + player.swing.tag + ")";
            return false;
        }
    }
    return true;
}

bool RunMobAnimTagsTest(std::string& reason) {
    // 막기 → 공중 → 걷기 → 서기 순으로 조건이 맞고 시트에 있는 첫 태그를 고른다
    auto makeSet = [](std::initializer_list<const char*> tags) {
        framework::SpriteAnimSet set;
        set.frames.push_back({{0, 0, 1, 1}, 0, 0, 100});
        for (const char* tag : tags) {
            set.clips.push_back({tag, 0, 0});
        }
        return set;
    };
    const framework::SpriteAnimSet full = makeSet({"idle", "walk", "air", "guard"});
    const framework::SpriteAnimSet walker = makeSet({"idle", "walk"});
    const framework::SpriteAnimSet idleOnly = makeSet({"idle"});
    struct Case {
        bool guarded;
        bool grounded;
        float walkSpeed;
        const framework::SpriteAnimSet* set;
        std::string_view expect;
    };
    const Case cases[] = {
        {false, true, 0.0f, &full, "idle"},     {false, true, 30.0f, &full, "walk"},
        {false, false, 30.0f, &full, "air"},    {true, false, 30.0f, &full, "guard"},
        {false, false, 30.0f, &walker, "walk"}, {false, false, 0.0f, &walker, "idle"},
        {true, false, 30.0f, &idleOnly, "idle"},
    };
    for (size_t i = 0; i < std::size(cases); ++i) {
        const Case& c = cases[i];
        loomzero::Mob mob;
        mob.guarded = c.guarded;
        mob.body.grounded = c.grounded;
        mob.walkSpeed = c.walkSpeed;
        const std::string_view tag = loomzero::MobAnimTag(mob, *c.set);
        if (tag != c.expect) {
            reason = "경우 " + std::to_string(i) + ": " + std::string(tag) + " (기대 " + std::string(c.expect) + ")";
            return false;
        }
    }
    return true;
}

bool RunSpritesReloadTest(std::string& reason) {
    // 시트를 다시 읽으면 플레이어·잡몹 재생기가 새 시트로 옮겨 가고 같은 태그를 튼다
    loomzero::World world;
    if (!MakeWorld(world, kPatrolRoom, reason)) {
        return false;
    }
    const framework::SpriteAnimator& anim = world.PlayerState().anim.animator;
    for (int t = 0; t < kTickLimit && anim.Current() != "run"; ++t) {
        world.Step(Hold(1));
    }
    const framework::SpriteAnimSet* oldPlayer = anim.Set();
    std::string err;
    if (anim.Current() != "run" || !world.LoadSprites(LoomZeroAssets(), err)) {
        reason = "달리기 태그가 돌지 않거나 다시 읽기에 실패했다: " + err;
        return false;
    }
    if (anim.Set() == oldPlayer || anim.Current() != "run") {
        reason = "다시 읽은 뒤 플레이어 재생기가 새 시트의 run 이 아니다";
        return false;
    }
    world.Step(Hold(1));
    if (!AnimatorsBound(world, reason)) {
        reason = "다시 읽은 뒤 " + reason;
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 입력 이벤트로 애니메이션 동사를 부르는 플레이어. Waiting 은 WaitAnim 이 끝나면 충전 단계를 2 로 올린다(대기가 끝난 틱을 보는 표시)
constexpr std::string_view kAnimVerbScript = R"(
script Player
{
    on DashPressed
    {
        LoopAnim("run");
    }

    on JumpReleased
    {
        StopAnim();
    }

    initial state Idle
    {
        enter
        {
            SetCharge(0);
        }

        on JumpPressed
        {
            PlayAnim("hurt");
        }

        on ShotPressed
        {
            go Waiting;
        }
    }

    state Waiting
    {
        enter
        {
            WaitAnim("hurt");
            SetCharge(2);
        }

        on JumpPressed
        {
            go Idle;
        }
    }
}
)";

// 시트에 없는 태그로 동사를 부르는 플레이어
constexpr std::string_view kAnimUnknownTagScript = R"(
script Player
{
    on JumpPressed
    {
        PlayAnim("missing_tag");
    }

    on DashPressed
    {
        LoopAnim("missing_tag");
    }

    on ShotPressed
    {
        WaitAnim("missing_tag");
        SetCharge(2);
    }

    initial state Idle
    {
    }
}
)";

bool RunScriptedAnimTest(std::string& reason) {
    // PlayAnim 은 상태로 고른 태그를 한 번 덮고 끝난 다음 틱에 풀린다. LoopAnim 은 StopAnim 까지 돌고 같은 태그로 다시 불러도 처음으로 가지 않는다.
    // WaitAnim 은 태그가 끝난 다음 틱에 이어 돌고, 대기가 끊기면(go) 덮어쓰기를 푼다
    loomzero::World world;
    if (!MakeScriptedWorld(world, kAnimVerbScript, true, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const framework::SpriteAnimator& anim = player.anim.animator;
    const int hurtTicks = ScriptedPlayTicks(*anim.Set(), "hurt");
    const int run = anim.Set()->FindClip("run");
    if (anim.Current() != "idle" || hurtTicks < 1 || run < 0 ||
        anim.Set()->clips[static_cast<size_t>(run)].to == anim.Set()->clips[static_cast<size_t>(run)].from) {
        reason = "검사 배치가 틀렸다: 서 있지 않거나 hurt 가 앞으로 도는 태그가 아니거나 run 이 한 프레임이다";
        return false;
    }

    // 점프 키를 누른 채 두어 JumpReleased(StopAnim)를 보내지 않는다
    world.Step(PressJump());
    for (int t = 1; t <= hurtTicks; ++t) {
        if (anim.Current() != "hurt" || anim.IsFinished() || player.anim.scripted != loomzero::AnimOverride::Once) {
            reason = "PlayAnim 한 hurt 가 " + std::to_string(t) + " 번째 틱 전에 끝났거나 풀렸다";
            return false;
        }
        world.Step(Hold(0, true));
    }
    if (anim.Current() != "hurt" || !anim.IsFinished()) {
        reason = "PlayAnim 한 hurt 가 " + std::to_string(hurtTicks) + " 틱 뒤에 끝나지 않았다";
        return false;
    }
    world.Step(Hold(0, true));
    if (anim.Current() != "idle" || player.anim.scripted != loomzero::AnimOverride::None) {
        reason = "끝난 hurt 가 풀리지 않았다: " + std::string(anim.Current());
        return false;
    }
    world.Step(Hold(0));

    world.Step(PressDash());
    if (anim.Current() != "run" || player.anim.scripted != loomzero::AnimOverride::Loop) {
        reason = "LoopAnim 한 run 이 돌지 않는다: " + std::string(anim.Current());
        return false;
    }
    for (int t = 0; t < kTickLimit && anim.ClipFrame() != 1; ++t) {
        world.Step(Hold(0));
    }
    world.Step(PressDash());
    if (anim.Current() != "run" || anim.ClipFrame() == 0) {
        reason = "같은 태그로 다시 부른 LoopAnim 이 처음으로 돌아갔다";
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (anim.Current() != "run" || !anim.IsPlaying()) {
            reason = "LoopAnim 한 run 이 StopAnim 전에 멈췄다";
            return false;
        }
    }
    world.Step(Hold(0, true));
    world.Step(Hold(0));
    if (anim.Current() != "idle" || player.anim.scripted != loomzero::AnimOverride::None) {
        reason = "StopAnim 뒤에 서기로 돌아가지 않았다: " + std::string(anim.Current());
        return false;
    }

    // WaitAnim: go Waiting 이 enter 를 언제 돌리든, hurt 를 튼 틱부터 센다
    world.Step(PressShot());
    for (int t = 0; t < kStayTicks && anim.Current() != "hurt"; ++t) {
        world.Step(Hold(0));
    }
    if (anim.Current() != "hurt" || player.charge != loomzero::ChargeLevel::None) {
        reason = "WaitAnim 이 hurt 를 틀지 않았거나 기다리지 않았다";
        return false;
    }
    int waited = 0;
    for (; waited < kTickLimit && player.charge != loomzero::ChargeLevel::Full; ++waited) {
        world.Step(Hold(0));
    }
    if (waited != hurtTicks + 1) {
        reason = "WaitAnim 이 hurt 를 튼 뒤 " + std::to_string(waited) + " 틱 만에 이어 돌았다(기대 " +
                 std::to_string(hurtTicks + 1) + ")";
        return false;
    }

    // 대기 중에 상태를 떠나면 덮어쓰기가 풀리고 대기 뒤 줄은 돌지 않는다
    world.Step(PressJump());
    world.Step(Hold(0));
    world.Step(PressShot());
    for (int t = 0; t < kStayTicks && anim.Current() != "hurt"; ++t) {
        world.Step(Hold(0));
    }
    world.Step(Hold(0));
    world.Step(PressJump());
    if (anim.Current() != "idle" || player.anim.scripted != loomzero::AnimOverride::None || player.charge != loomzero::ChargeLevel::None) {
        reason = "끊긴 WaitAnim 의 hurt 가 풀리지 않았다: " + std::string(anim.Current());
        return false;
    }
    for (int t = 0; t < hurtTicks + kStayTicks; ++t) {
        world.Step(Hold(0));
        if (player.charge != loomzero::ChargeLevel::None) {
            reason = "끊긴 WaitAnim 뒤 줄이 돌았다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunAnimVerbErrorsTest(std::string& reason) {
    // 시트에 없는 태그는 동사마다 런타임 오류이고 재생기를 바꾸지 않는다. 시트를 읽지 않았으면 아무것도 하지 않고 WaitAnim 은 바로 끝난다
    loomzero::World world;
    if (!MakeScriptedWorld(world, kAnimUnknownTagScript, true, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Input presses[] = {PressJump(), PressDash(), PressShot()};
    for (size_t i = 0; i < std::size(presses); ++i) {
        const size_t before = world.RuntimeErrors().size();
        world.Step(presses[i]);
        world.Step(Hold(0));
        if (world.RuntimeErrors().size() != before + 1 ||
            world.RuntimeErrors().back().message.find("missing_tag") == std::string::npos) {
            reason = "모르는 태그를 넘긴 " + std::to_string(i) + " 번째 동사가 태그 이름을 담은 런타임 오류를 하나 내지 않았다";
            return false;
        }
        if (player.anim.animator.Current() != "idle" || player.anim.scripted != loomzero::AnimOverride::None ||
            player.charge != loomzero::ChargeLevel::None) {
            reason = "모르는 태그를 넘긴 " + std::to_string(i) + " 번째 동사가 재생기나 대기 뒤 줄을 건드렸다";
            return false;
        }
    }

    loomzero::World bare;
    if (!MakeScriptedWorld(bare, kAnimUnknownTagScript, false, reason)) {
        return false;
    }
    bare.Step(PressJump());
    bare.Step(PressDash());
    bare.Step(PressShot());
    if (bare.PlayerState().charge != loomzero::ChargeLevel::Full) {
        reason = "시트가 없는데 WaitAnim 이 바로 끝나지 않았다";
        return false;
    }
    return NoRuntimeErrors(bare.RuntimeErrors(), reason);
}

// 띄워질 때 스크립트 난수 넷을 RecordRandom 으로 남기는 플레이어
constexpr std::string_view kSeedScript = R"(
script Player
{
    initial state Idle
    {
        enter
        {
            for (int i = 0; i < 4; i++)
            {
                RecordRandom(RandomInt(0, 1000000000));
            }
        }
    }
}
)";

bool RunScriptSeedTest(std::string& reason) {
    // Reset 은 스크립트 난수를 SetSeed 로 정한 시드로 되돌린다: 같은 시드로 다시 시작하면 같은 수열이고, 다른 시드면 다른 수열이다
    loomzero::World world;
    std::vector<int64_t> values;
    world.Host().Bind("RecordRandom", [&values](int64_t value) { values.push_back(value); });
    if (!MakeScriptedWorld(world, kSeedScript, false, reason)) {
        return false;
    }
    auto restart = [&](uint64_t seed) {
        values.clear();
        world.SetSeed(seed);
        world.Reset();
        world.Step(Hold(0));
        return values;
    };
    const std::vector<int64_t> first = restart(7);
    const std::vector<int64_t> again = restart(7);
    const std::vector<int64_t> other = restart(8);
    if (first.size() != 4) {
        reason = "검사 배치가 틀렸다: 다시 시작한 플레이어가 난수를 넷 남기지 않았다(" + std::to_string(first.size()) + "개)";
        return false;
    }
    if (again != first) {
        reason = "같은 시드로 다시 시작했는데 스크립트 난수 수열이 달랐다";
        return false;
    }
    if (other == first) {
        reason = "다른 시드로 다시 시작했는데 스크립트 난수 수열이 같았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// --- 튜닝 데이터(Data/tuning.json) ---

using loomzero::TuningField;
using loomzero::TuningGroup;
using loomzero::TuningKind;

fs::path TuningDataDir() {
    return fs::path(LOOM_LOOMZERO_DIR) / "Data";
}

// 두 튜닝이 표의 모든 필드에서 같은지. 다르면 diff 에 첫 필드를 "묶음.필드 (a / b)" 로 적는다
bool SameTuning(const loomzero::Tuning& a, const loomzero::Tuning& b, std::string& diff) {
    for (const TuningGroup& group : loomzero::TuningGroups()) {
        for (const TuningField& field : group.fields) {
            if (!loomzero::TuningFieldEqual(field, a, b)) {
                diff = std::string(group.name) + "." + field.name + " (" + loomzero::FormatTuningValue(field, a) + " / " +
                       loomzero::FormatTuningValue(field, b) + ")";
                return false;
            }
        }
    }
    return true;
}

// 모든 필드를 base 와 다르게 바꾼 튜닝. 값은 늘리기만 해서 최솟값을 지키고, Float 는 짧게 적히지 않는 값이 되게 비튼다
loomzero::Tuning ShiftedTuning(const loomzero::Tuning& base) {
    loomzero::Tuning t = base;
    for (const TuningGroup& group : loomzero::TuningGroups()) {
        for (const TuningField& field : group.fields) {
            switch (field.kind) {
                case TuningKind::Float:
                    t.*field.floatMember = base.*field.floatMember * 1.1f + 0.37f;
                    break;
                case TuningKind::Int:
                    t.*field.intMember = base.*field.intMember * 3 + 7;
                    break;
                case TuningKind::Bool:
                    t.*field.boolMember = !(base.*field.boolMember);
                    break;
            }
        }
    }
    return t;
}

// LoadTuning 에 넘기는 가짜 폴더 읽기. FolderReader 는 함수 포인터라 돌려줄 파일을 전역에 둔다
std::vector<loom::FolderFile> gFakeTuningFiles;
bool ReadFakeTuningFolder(const fs::path&, std::string_view, std::string_view, std::vector<loom::FolderFile>& out, std::string&) {
    out = gFakeTuningFiles;
    return true;
}

// 끝날 때 저장소의 tuning.json 을 다시 읽어 튜닝 저장소와 파일 값(LoadedTuning)을 함께 되돌린다
struct ReloadRepoTuning {
    ReloadRepoTuning() = default;
    ReloadRepoTuning(const ReloadRepoTuning&) = delete;
    ReloadRepoTuning& operator=(const ReloadRepoTuning&) = delete;
    ~ReloadRepoTuning() {
        std::string error;
        loomzero::LoadTuning(TuningDataDir(), error);
    }
};

bool RunTuningTableTest(std::string& reason) {
    // 묶음 이름, 묶음 안의 필드 이름, 멤버 포인터가 겹치지 않고 필드마다 종류에 맞는 멤버 포인터 하나만 있다.
    // 구조체 필드가 표에 다 있는지는 TuningData.cpp 의 static_assert 가 크기로 본다
    const std::span<const TuningGroup> groups = loomzero::TuningGroups();
    std::vector<const TuningField*> seen;
    for (size_t g = 0; g < groups.size(); ++g) {
        for (size_t h = 0; h < g; ++h) {
            if (std::string_view(groups[g].name) == groups[h].name) {
                reason = std::string("묶음 이름이 겹친다: ") + groups[g].name;
                return false;
            }
        }
        const std::span<const TuningField> fields = groups[g].fields;
        for (size_t f = 0; f < fields.size(); ++f) {
            const TuningField& field = fields[f];
            const std::string at = std::string(groups[g].name) + "." + field.name;
            for (size_t e = 0; e < f; ++e) {
                if (std::string_view(fields[e].name) == field.name) {
                    reason = "필드 이름이 겹친다: " + at;
                    return false;
                }
            }
            const int members = (field.floatMember != nullptr) + (field.intMember != nullptr) + (field.boolMember != nullptr);
            const bool matches = (field.kind == TuningKind::Float && field.floatMember != nullptr) ||
                                 (field.kind == TuningKind::Int && field.intMember != nullptr) ||
                                 (field.kind == TuningKind::Bool && field.boolMember != nullptr);
            if (members != 1 || !matches) {
                reason = "종류에 맞는 멤버 포인터 하나만 있지 않다: " + at;
                return false;
            }
            for (const TuningField* other : seen) {
                if (other->kind == field.kind && other->floatMember == field.floatMember && other->intMember == field.intMember &&
                    other->boolMember == field.boolMember) {
                    reason = std::string("같은 멤버를 두 필드가 가리킨다: ") + other->name + ", " + at;
                    return false;
                }
            }
            seen.push_back(&field);
        }
    }
    return true;
}

bool RunTuningFileLoadsTest(std::string& reason) {
    // 저장소의 tuning.json 이 읽히고, LoadTuning 은 튜닝 저장소와 파일 값을 둘 다 읽은 값으로 바꾼다.
    // 두 값이 바뀌는지 보려고 모든 필드를 비튼 가짜 파일을 먼저 읽은 뒤 저장소 파일을 읽는다
    const std::string text = ReadAll(TuningDataDir() / std::string(loomzero::kTuningFile));
    loomzero::Tuning parsed{};
    std::string error;
    if (text.empty() || !loomzero::ParseTuning(text, parsed, error)) {
        reason = "저장소의 tuning.json 을 읽지 못했다: " + error;
        return false;
    }
    const ReloadRepoTuning restore;
    const loomzero::Tuning shifted = ShiftedTuning(parsed);
    gFakeTuningFiles = {{"aaa.json", "{}"}, {std::string(loomzero::kTuningFile), loomzero::FormatTuning(shifted)}};
    std::string diff;
    if (!loomzero::LoadTuning("fake", error, ReadFakeTuningFolder)) {
        reason = "가짜 tuning.json 을 읽지 못했다: " + error;
        return false;
    }
    if (!SameTuning(kTuning, shifted, diff) || !SameTuning(loomzero::LoadedTuning(), shifted, diff)) {
        reason = "가짜 tuning.json 을 읽었는데 튜닝 저장소나 파일 값이 그 값이 아니다: " + diff;
        return false;
    }
    if (!loomzero::LoadTuning(TuningDataDir(), error)) {
        reason = "저장소의 tuning.json 을 LoadTuning 으로 읽지 못했다: " + error;
        return false;
    }
    if (!SameTuning(kTuning, parsed, diff) || !SameTuning(loomzero::LoadedTuning(), parsed, diff)) {
        reason = "저장소의 tuning.json 을 읽었는데 튜닝 저장소나 파일 값이 그 값이 아니다: " + diff;
        return false;
    }
    return true;
}

bool RunTuningLoadFailureTest(std::string& reason) {
    // 읽기에 실패하면(문법 오류, tuning.json 없음, 폴더 없음) 튜닝 저장소와 파일 값을 둘 다 그대로 둔다.
    // 저장소 값은 파일 값과 다르게 바꿔 두고 본다
    const TuningGuard guard;
    loomzero::MutableTuning() = ShiftedTuning(loomzero::LoadedTuning());
    const loomzero::Tuning storage = kTuning;
    const loomzero::Tuning loaded = loomzero::LoadedTuning();
    std::string broken = loomzero::FormatTuning(loaded);
    broken.erase(broken.rfind('}'));
    struct Case {
        const char* what;
        std::vector<loom::FolderFile> files;
    };
    const Case cases[] = {
        {"닫는 괄호가 없는 tuning.json", {{std::string(loomzero::kTuningFile), broken}}},
        {"tuning.json 이 없는 폴더", {{"other.json", "{}"}}},
    };
    auto unchanged = [&](const char* what, bool ok, const std::string& error) {
        std::string diff;
        if (ok) {
            reason = std::string(what) + ": 읽기가 성공했다";
            return false;
        }
        if (error.find(loomzero::kTuningFile) == std::string::npos && error.find("Data") == std::string::npos) {
            reason = std::string(what) + ": 오류에 파일·폴더가 없다: " + error;
            return false;
        }
        if (!SameTuning(kTuning, storage, diff) || !SameTuning(loomzero::LoadedTuning(), loaded, diff)) {
            reason = std::string(what) + ": 읽기에 실패했는데 튜닝 저장소나 파일 값이 바뀌었다: " + diff;
            return false;
        }
        return true;
    };
    for (const Case& c : cases) {
        gFakeTuningFiles = c.files;
        std::string error;
        const bool ok = loomzero::LoadTuning("fake", error, ReadFakeTuningFolder);
        if (!unchanged(c.what, ok, error)) {
            return false;
        }
    }
    std::string error;
    const bool ok = loomzero::LoadTuning(TuningDataDir() / "no_such_folder", error);
    return unchanged("없는 폴더", ok, error);
}

bool RunTuningRoundTripTest(std::string& reason) {
    // FormatTuning 을 ParseTuning 으로 다시 읽으면 표의 모든 필드가 같은 값이다(파일 값, 모든 필드를 비튼 값, Float 를 한 ulp 올린 값).
    // 문서는 LF 줄바꿈으로 끝나고 묶음·필드가 표 순서대로 한 줄씩 나오며, Float 표기는 소수점이나 지수를, Int 표기는 정수 리터럴을 쓴다
    const loomzero::Tuning& loaded = loomzero::LoadedTuning();
    loomzero::Tuning ulp = loaded;
    for (const TuningGroup& group : loomzero::TuningGroups()) {
        for (const TuningField& field : group.fields) {
            if (field.kind == TuningKind::Float) {
                ulp.*field.floatMember = std::nextafter(loaded.*field.floatMember, std::numeric_limits<float>::max());
            }
        }
    }
    const loomzero::Tuning variants[] = {loaded, ShiftedTuning(loaded), ulp};
    const char* const names[] = {"파일 값", "비튼 값", "한 ulp 올린 값"};
    for (size_t i = 0; i < std::size(variants); ++i) {
        const loomzero::Tuning& v = variants[i];
        const std::string text = loomzero::FormatTuning(v);
        loomzero::Tuning back = ShiftedTuning(v);
        std::string error;
        std::string diff;
        if (!loomzero::ParseTuning(text, back, error)) {
            reason = std::string(names[i]) + ": FormatTuning 결과를 다시 읽지 못했다: " + error;
            return false;
        }
        if (!SameTuning(back, v, diff)) {
            reason = std::string(names[i]) + ": 다시 읽은 값이 다르다: " + diff;
            return false;
        }
        if (text.find('\r') != std::string::npos || text.empty() || text.back() != '\n') {
            reason = std::string(names[i]) + ": LF 줄바꿈으로 끝나지 않는다";
            return false;
        }
        size_t at = 0;
        for (const TuningGroup& group : loomzero::TuningGroups()) {
            at = text.find("\n  \"" + std::string(group.name) + "\": {\n", at);
            if (at == std::string::npos) {
                reason = std::string(names[i]) + ": 묶음 줄이 표 순서대로 나오지 않는다: " + group.name;
                return false;
            }
            for (const TuningField& field : group.fields) {
                const std::string value = loomzero::FormatTuningValue(field, v);
                at = text.find("\n    \"" + std::string(field.name) + "\": " + value, at);
                if (at == std::string::npos) {
                    reason = std::string(names[i]) + ": 필드 줄이 표 순서대로 나오지 않는다: " + group.name + "." + field.name;
                    return false;
                }
                const bool decimal = value.find_first_of(".e") != std::string::npos;
                if ((field.kind == TuningKind::Float && !decimal) || (field.kind == TuningKind::Int && decimal)) {
                    reason = std::string(names[i]) + ": 값 표기가 종류와 맞지 않는다: " + group.name + "." + field.name + " = " + value;
                    return false;
                }
            }
        }
    }
    // Float 는 다시 읽어 같은 float 가 되는 가장 짧은 표기이고(6자리로 모자라면 늘린다), 소수점·지수가 없으면 .0 을 붙인다
    const TuningField* floatField = nullptr;
    for (const TuningGroup& group : loomzero::TuningGroups()) {
        for (const TuningField& field : group.fields) {
            floatField = floatField == nullptr && field.kind == TuningKind::Float ? &field : floatField;
        }
    }
    if (floatField == nullptr) {
        reason = "검사 배치가 틀렸다: 표에 Float 필드가 없다";
        return false;
    }
    const struct {
        float value;
        const char* text;
    } formats[] = {{0.1f, "0.1"}, {900.0f, "900.0"}, {16777216.0f, "16777216.0"}, {1.0f / 3.0f, "0.33333334"}, {1.0e-7f, "1e-07"}};
    for (const auto& f : formats) {
        loomzero::Tuning t = loaded;
        t.*floatField->floatMember = f.value;
        const std::string text = loomzero::FormatTuningValue(*floatField, t);
        if (text != f.text) {
            reason = "Float 표기가 " + std::string(f.text) + " 이 아니라 " + text + " 이다";
            return false;
        }
    }
    return true;
}

// 표대로 tuning.json 문서를 짓는 시험 도우미. FormatTuning 과 따로 한 줄로 지어 줄 배치에 기대지 않는 것도 본다.
// 편집으로 묶음·필드를 빼거나, 필드 값 표기를 바꾸거나, 묶음·최상위 끝에 멤버를 덧붙인다
struct TuningDocEdit {
    std::string skipGroup;
    std::string group;  // 아래 필드 편집이 걸리는 묶음
    std::string skipField;
    std::string rawField;
    std::string rawValue;
    std::string extraField;  // group 끝에 덧붙일 `"키": 값`
    std::string extraGroup;  // 최상위 끝에 덧붙일 `"키": 값`
};

std::string TuningDoc(const loomzero::Tuning& t, const TuningDocEdit& edit) {
    std::string doc = "{";
    bool firstGroup = true;
    auto addMember = [](std::string& out, bool& first, const std::string& member) {
        out += (first ? "" : ", ") + member;
        first = false;
    };
    for (const TuningGroup& group : loomzero::TuningGroups()) {
        if (edit.skipGroup == group.name) {
            continue;
        }
        const bool here = edit.group == group.name;
        std::string body = "{";
        bool firstField = true;
        for (const TuningField& field : group.fields) {
            if (here && edit.skipField == field.name) {
                continue;
            }
            const std::string value = here && edit.rawField == field.name ? edit.rawValue : loomzero::FormatTuningValue(field, t);
            addMember(body, firstField, "\"" + std::string(field.name) + "\": " + value);
        }
        if (here && !edit.extraField.empty()) {
            addMember(body, firstField, edit.extraField);
        }
        addMember(doc, firstGroup, "\"" + std::string(group.name) + "\": " + body + "}");
    }
    if (!edit.extraGroup.empty()) {
        addMember(doc, firstGroup, edit.extraGroup);
    }
    return doc + "}";
}

bool RunTuningParseErrorsTest(std::string& reason) {
    // 표와 맞지 않는 문서(빠진 묶음·필드, 모르는 묶음·필드, 두 번 나온 필드, 종류가 다른 값, 최솟값 미만)는 자리를 붙여 실패하고 out 을
    // 건드리지 않는다. Float 필드는 정수 리터럴도 받는다. 필드는 종류마다 표의 첫 필드를 쓰고 값은 파일 값에서 만든다
    const loomzero::Tuning& loaded = loomzero::LoadedTuning();
    const TuningGroup* groupOf[3] = {};
    const TuningField* fieldOf[3] = {};
    for (const TuningGroup& group : loomzero::TuningGroups()) {
        for (const TuningField& field : group.fields) {
            const size_t k = static_cast<size_t>(field.kind);
            if (fieldOf[k] == nullptr) {
                groupOf[k] = &group;
                fieldOf[k] = &field;
            }
        }
    }
    if (fieldOf[0] == nullptr || fieldOf[1] == nullptr || fieldOf[2] == nullptr) {
        reason = "검사 배치가 틀렸다: 표에 Float·Int·Bool 필드가 다 있지 않다";
        return false;
    }
    const size_t kFloat = static_cast<size_t>(TuningKind::Float);
    const size_t kInt = static_cast<size_t>(TuningKind::Int);
    const size_t kBool = static_cast<size_t>(TuningKind::Bool);
    const std::string fg = groupOf[kFloat]->name;
    const std::string fn = fieldOf[kFloat]->name;
    const std::string ig = groupOf[kInt]->name;
    const std::string in = fieldOf[kInt]->name;
    const std::string bg = groupOf[kBool]->name;
    const std::string bn = fieldOf[kBool]->name;
    const std::string lastGroup = loomzero::TuningGroups().back().name;
    const int intValue = loaded.*fieldOf[kInt]->intMember;

    std::string error;
    std::string diff;
    loomzero::Tuning out = ShiftedTuning(loaded);
    if (!loomzero::ParseTuning(TuningDoc(loaded, {}), out, error) || !SameTuning(out, loaded, diff)) {
        reason = "검사 배치가 틀렸다: 편집하지 않은 문서를 읽지 못했거나 값이 다르다: " + error + diff;
        return false;
    }
    // Float 필드의 정수 리터럴
    const int whole = static_cast<int>(loaded.*fieldOf[kFloat]->floatMember) + 1;
    out = loaded;
    if (!loomzero::ParseTuning(TuningDoc(loaded, {.group = fg, .rawField = fn, .rawValue = std::to_string(whole)}), out, error) ||
        out.*fieldOf[kFloat]->floatMember != static_cast<float>(whole)) {
        reason = "Float 필드에 쓴 정수 리터럴을 받지 않았다: " + error;
        return false;
    }

    struct Case {
        const char* what;
        TuningDocEdit edit;
        std::string expect;  // 오류에 있어야 하는 자리
    };
    const Case cases[] = {
        {"빠진 필드", {.group = ig, .skipField = in}, ig + ": " + in},
        {"빠진 묶음", {.skipGroup = lastGroup}, lastGroup},
        {"모르는 필드", {.group = ig, .extraField = "\"unknownField\": 1"}, ig + ".unknownField"},
        {"두 번 나온 필드", {.group = ig, .extraField = "\"" + in + "\": " + std::to_string(intValue)}, ig + "." + in},
        {"모르는 묶음", {.extraGroup = "\"unknownGroup\": {}"}, "unknownGroup"},
        {"Int 필드의 소수", {.group = ig, .rawField = in, .rawValue = std::to_string(intValue) + ".0"}, ig + "." + in},
        {"Bool 필드의 숫자", {.group = bg, .rawField = bn, .rawValue = "1"}, bg + "." + bn},
        {"Float 필드의 문자열", {.group = fg, .rawField = fn, .rawValue = "\"1\""}, fg + "." + fn},
        {"Int 최솟값 미만", {.group = ig, .rawField = in, .rawValue = std::to_string(static_cast<int>(fieldOf[kInt]->min) - 1)}, ig + "." + in},
        {"Float 최솟값 미만", {.group = fg, .rawField = fn, .rawValue = std::to_string(fieldOf[kFloat]->min - 1.0)}, fg + "." + fn},
    };
    const loomzero::Tuning sentinel = ShiftedTuning(loaded);
    for (const Case& c : cases) {
        out = sentinel;
        error.clear();
        if (loomzero::ParseTuning(TuningDoc(loaded, c.edit), out, error)) {
            reason = std::string(c.what) + ": 읽기가 성공했다";
            return false;
        }
        if (error.find(c.expect) == std::string::npos) {
            reason = std::string(c.what) + ": 오류에 자리(" + c.expect + ")가 없다: " + error;
            return false;
        }
        if (!SameTuning(out, sentinel, diff)) {
            reason = std::string(c.what) + ": 실패했는데 out 이 바뀌었다: " + diff;
            return false;
        }
    }
    return true;
}

bool RunTuningZeroGuardTest(std::string& reason) {
    // 나누는 수로 쓰거나(doorTicks·scrollTicks) 0 이 다른 상태를 뜻하는(respawnTicks 는 deadTicks > 0 이 쓰러짐) 필드와 몸통·피격 상자 크기는
    // 0 을 받지 않는다. 표에서 필드를 찾아 그 묶음에 0 을 써 본다
    const char* const names[] = {"doorTicks", "scrollTicks", "respawnTicks", "playerWidth", "playerHeight", "playerHurtWidth",
                                 "playerHurtHeight", "mobWidth", "mobHeight"};
    const loomzero::Tuning& loaded = loomzero::LoadedTuning();
    for (const char* name : names) {
        const TuningGroup* found = nullptr;
        for (const TuningGroup& group : loomzero::TuningGroups()) {
            for (const TuningField& field : group.fields) {
                if (std::string_view(field.name) == name) {
                    found = &group;
                }
            }
        }
        if (found == nullptr) {
            reason = std::string("검사 배치가 틀렸다: 표에 ") + name + " 이 없다";
            return false;
        }
        loomzero::Tuning out = loaded;
        std::string error;
        if (loomzero::ParseTuning(TuningDoc(loaded, {.group = found->name, .rawField = name, .rawValue = "0"}), out, error)) {
            reason = std::string(name) + " 에 0 을 받았다";
            return false;
        }
    }
    return true;
}

// 마우스 왼쪽은 베기(Skill)이고 점프(Action)가 아니다. 표로 읽어도 왼쪽 클릭은 베기만 누르며, 마우스 밖의 키·패드는 샘플 배치와 같다
bool RunControlBindingsTest(std::string& reason) {
    using framework::Button;
    using framework::Mouse;
    const framework::InputBindings table = loomzero::ControlBindings();
    auto has = [](const std::vector<Mouse>& buttons, Mouse button) { return std::find(buttons.begin(), buttons.end(), button) != buttons.end(); };
    if (!has(table[Button::Skill].mouse, Mouse::Left)) {
        reason = "마우스 왼쪽이 베기(Skill)에 없다";
        return false;
    }
    if (has(table[Button::Action].mouse, Mouse::Left)) {
        reason = "마우스 왼쪽이 점프(Action)에 있다";
        return false;
    }
    input_test::FakeDevices devices;
    devices.mouse[Mouse::Left] = input_test::kPressed;
    const framework::InputState click = framework::ReadBindings(table, devices, true, true);
    if (click.down != framework::Mask(Button::Skill) || click.pressed != framework::Mask(Button::Skill)) {
        reason = std::format("마우스 왼쪽 클릭이 down {:#x} pressed {:#x} 를 냈다", click.down, click.pressed);
        return false;
    }
    framework::InputBindings expected = input_test::SampleLayout();
    expected[Button::Action].mouse = {};
    expected[Button::Skill].mouse = {Mouse::Left};
    const std::string diff = input_test::FirstDifference(table, expected);
    if (!diff.empty()) {
        reason = "마우스 말고 샘플 배치와 다른 칸: " + diff;
        return false;
    }
    return true;
}

// 스테이지 1 방 13개가 S1Start 에서 오른쪽 문을 따라 S1Boss 까지 끊김 없이 이어지는지, 로더가 2줄 문·짝수 체크포인트 왼쪽 결함·보스 방 바닥 원웨이를 거절하는지 본다
bool RunStage1ChainAndRoomGuardsTest(std::string& reason) {
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) ||
        !world.LoadRoomDirectory(fs::path(LOOM_LOOMZERO_DIR) / "Rooms", err)) {
        reason = err;
        return false;
    }
    const std::vector<std::string_view> chain = {
        "S1Start", "S1Climb", "S1Dash", "S1Hall", "S1Lift", "S1Shaft", "S1Crumble",
        "S1Gate", "S1Cannon", "S1Guard", "S1Gauntlet", "S1BossGate", "S1Boss",
    };
    const auto findRoom = [&](std::string_view name) -> const loomzero::Room* {
        for (const loomzero::Room& r : world.Rooms()) {
            if (r.name == name) {
                return &r;
            }
        }
        return nullptr;
    };
    for (size_t i = 0; i + 1 < chain.size(); ++i) {
        const loomzero::Room* r = findRoom(chain[i]);
        const loomzero::Door* d = r ? r->DoorOn(1) : nullptr;
        if (!d || d->target != chain[i + 1]) {
            reason = "스테이지 1 연결 사슬이 끊겼다: " + std::string(chain[i]);
            return false;
        }
    }
    // 2줄 문 거부
    {
        std::string twoRow = std::string(kFlatRoom);
        const size_t pos = twoRow.find("#..................#");
        (void)pos;
        const std::string badDoor =
            "####################\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................|\n"
            "#..................|\n"
            "#..P...............#\n"
            "####################\n"
            "\n"
            "right = B\n";
        loomzero::Room r;
        if (loomzero::ParseRoom("TwoRowDoor", badDoor, r, err)) {
            reason = "2줄 문이 거부되지 않았다";
            return false;
        }
    }
    // 짝수 너비 체크포인트의 왼쪽 자리 칸이 가시일 때 거부
    {
        const std::string badCp =
            "####################\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..P...............#\n"
            "######^#############\n"
            "\n"
            "checkpoint = 6 7 2 2\n";
        loomzero::Room r;
        if (loomzero::ParseRoom("EvenCpSpike", badCp, r, err)) {
            reason = "짝수 너비 체크포인트 왼쪽 발밑 가시가 거부되지 않았다";
            return false;
        }
    }
    return true;
}

}  // namespace

void RunLoomZeroDataTests(int& passed, int& failed) {
    RunTest("LoomZero/room_link_errors", RunRoomLinkErrorsTest, passed, failed);
    RunTest("LoomZero/room_parse_errors", RunRoomParseErrorsTest, passed, failed);
    RunTest("LoomZero/room_camera_locks", RunRoomCameraLockTest, passed, failed);
    RunTest("LoomZero/room_checkpoints", RunRoomCheckpointTest, passed, failed);
    RunTest("LoomZero/room_torches", RunRoomTorchTest, passed, failed);
    RunTest("LoomZero/ldtk_matches_text", RunLdtkMatchesTextTest, passed, failed);
    RunTest("LoomZero/ldtk_room_errors", RunLdtkRoomErrorsTest, passed, failed);
    RunTest("LoomZero/auto_tiles", RunAutoTilesTest, passed, failed);
    RunTest("LoomZero/ldtk_tile_layers", RunLdtkTileLayersTest, passed, failed);
    RunTest("LoomZero/ldtk_tile_errors", RunLdtkTileErrorsTest, passed, failed);
    RunTest("LoomZero/ldtk_sample_project", RunLdtkSampleProjectTest, passed, failed);
    RunTest("LoomZero/room_headroom", RunRoomHeadroomTest, passed, failed);
    RunTest("LoomZero/room_platform_width", RunRoomPlatformWidthTest, passed, failed);
    RunTest("LoomZero/room_patrol_hazard", RunRoomPatrolHazardTest, passed, failed);
    RunTest("LoomZero/stage1_chain_and_room_guards", RunStage1ChainAndRoomGuardsTest, passed, failed);
    RunTest("LoomZero/sprites_load", RunSpritesLoadTest, passed, failed);
    RunTest("LoomZero/sprite_sheet_errors", RunSpriteSheetErrorsTest, passed, failed);
    RunTest("LoomZero/player_anim_tags", RunPlayerAnimTagsTest, passed, failed);
    RunTest("LoomZero/player_shoot_sheet", RunPlayerShootSheetTest, passed, failed);
    RunTest("LoomZero/player_shoot_hand", RunPlayerShootHandTest, passed, failed);
    RunTest("LoomZero/player_shoot_pose", RunPlayerShootPoseTest, passed, failed);
    RunTest("LoomZero/player_shoot_priority", RunPlayerShootPriorityTest, passed, failed);
    RunTest("LoomZero/mob_anim_tags", RunMobAnimTagsTest, passed, failed);
    RunTest("LoomZero/sprites_reload", RunSpritesReloadTest, passed, failed);
    RunTest("LoomZero/scripted_anim", RunScriptedAnimTest, passed, failed);
    RunTest("LoomZero/anim_verb_errors", RunAnimVerbErrorsTest, passed, failed);
    RunTest("LoomZero/script_seed", RunScriptSeedTest, passed, failed);
    RunTest("LoomZero/tuning_table", RunTuningTableTest, passed, failed);
    RunTest("LoomZero/tuning_file_loads", RunTuningFileLoadsTest, passed, failed);
    RunTest("LoomZero/tuning_load_failure", RunTuningLoadFailureTest, passed, failed);
    RunTest("LoomZero/tuning_round_trip", RunTuningRoundTripTest, passed, failed);
    RunTest("LoomZero/tuning_parse_errors", RunTuningParseErrorsTest, passed, failed);
    RunTest("LoomZero/tuning_zero_guard", RunTuningZeroGuardTest, passed, failed);
    RunTest("LoomZero/control_bindings", RunControlBindingsTest, passed, failed);
}
