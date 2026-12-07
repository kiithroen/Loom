// 샘플 게임의 상점 방·골드·상인 대화 테스트 묶음이다. 가격·효과 같은 튜닝 값은 Data/shop.json 을 읽어 기대를 계산한다.

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "DialogueLayout.h"
#include "TestSupport.h"
#include "World.h"

namespace {

const game::Input kPressA{0.0f, 0.0f, true};

bool LoadFullWorld(game::World& world, std::string& reason) {
    std::string err;
    const fs::path gameDir(LOOM_TOPVIEW_DIR);
    if (!world.LoadRooms(gameDir / "Rooms", err) || !world.LoadData(gameDir / "Data", err) ||
        !world.LoadScripts(gameDir / "Scripts", err)) {
        reason = "게임 리소스 로드 실패: " + err;
        return false;
    }
    return true;
}

// 상점 방으로 옮기고 상인 스크립트의 enter 가 돌 때까지 몇 틱 돌린다
bool EnterShop(game::World& world, std::string& reason) {
    if (world.Floor().shopRoom < 0 || !world.TeleportToRoom(world.Floor().shopRoom)) {
        reason = "상점 방으로 옮기지 못했다";
        return false;
    }
    for (int i = 0; i < 3; ++i) {
        world.Step({});
    }
    if (world.Npcs().Empty()) {
        reason = "상점 방에 상인이 없다";
        return false;
    }
    return true;
}

const game::ShopShelf* ShelfAt(const game::World& world, int slot) {
    for (const game::ShopShelf& s : world.ShopShelves()) {
        if (s.roomIndex == world.CurrentRoomIndex() && s.slot == slot) {
            return &s;
        }
    }
    return nullptr;
}

bool WaitDialogueOpen(game::World& world) {
    for (int i = 0; i < 6 && !world.Dialogue().active; ++i) {
        world.Step({});
    }
    return world.Dialogue().active;
}

// 대사가 떠 있으면 A 로 다 드러낸 뒤 넘긴다. 선택지가 뜨거나 대화창이 닫히면 멈춘다
void AdvanceLine(game::World& world) {
    if (!world.Dialogue().active || world.Dialogue().choosing) {
        return;
    }
    if (world.Dialogue().revealed < world.Dialogue().textLength) {
        world.Step(kPressA);
    }
    world.Step(kPressA);
}

// 진열대 앞에 서서 A 를 눌러 흥정 대사를 연다
bool OpenOffer(game::World& world, const game::ShopShelf& shelf, std::string& reason) {
    world.SetPlayerPosition(game::TileCenter(shelf.tx), game::TileOrigin(shelf.ty) + 19.2f);
    world.Step(kPressA);
    if (!WaitDialogueOpen(world) || world.Dialogue().choosing) {
        reason = "진열대 앞 A 로 흥정 대사가 뜨지 않았다";
        return false;
    }
    if (world.Dialogue().text.find(std::string(world.ShopShelfName(shelf))) == std::string::npos) {
        reason = "흥정 대사에 물건 이름이 없다: " + world.Dialogue().text;
        return false;
    }
    return true;
}

bool TestShopGeneration(std::string& reason) {
    game::RoomTemplateSet withShop;
    std::string err;
    if (!withShop.LoadDirectory(fs::path(LOOM_TOPVIEW_DIR) / "Rooms", err)) {
        reason = "방 템플릿 로드 실패: " + err;
        return false;
    }
    // 상점 템플릿만 뺀 묶음. 상점이 없어도 보스·보물·보상 방은 같은 자리에 나와야 한다
    std::vector<std::string> names;
    std::vector<std::string> texts;
    for (size_t t = 0; t < game::kRoomTypeCount; ++t) {
        if (static_cast<game::RoomType>(t) == game::RoomType::Shop) {
            continue;
        }
        for (const game::RoomTemplate& tpl : withShop.Templates(static_cast<game::RoomType>(t))) {
            names.push_back(tpl.name);
            texts.push_back(ReadAll(fs::path(LOOM_TOPVIEW_DIR) / "Rooms" / tpl.name));
        }
    }
    std::vector<game::RoomTemplateUnit> units;
    for (size_t i = 0; i < names.size(); ++i) {
        units.push_back({names[i], texts[i]});
    }
    game::RoomTemplateSet noShop;
    if (!noShop.LoadUnits(units, err)) {
        reason = "상점 없는 템플릿 묶음 로드 실패: " + err;
        return false;
    }

    for (int floorNumber = 1; floorNumber <= game::kMaxFloors; ++floorNumber) {
        for (uint64_t seed = 0; seed < 200; ++seed) {
            const game::DungeonFloor floor = game::GenerateDungeonFloor(seed, withShop, floorNumber);
            const game::DungeonFloor plain = game::GenerateDungeonFloor(seed, noShop, floorNumber);
            int shops = 0;
            for (const game::DungeonRoom& r : floor.rooms) {
                shops += r.type == game::RoomType::Shop ? 1 : 0;
            }
            if (shops != 1 || floor.shopRoom < 0) {
                reason = std::format("{}층 시드 {}: 상점 방이 하나가 아니다 ({}개)", floorNumber, seed, shops);
                return false;
            }
            const game::DungeonRoom& shop = floor.rooms[static_cast<size_t>(floor.shopRoom)];
            if (shop.type != game::RoomType::Shop || shop.rewardCombat || !shop.cleared ||
                shop.npcSpawns.size() != 1 || shop.shopShelves.empty()) {
                reason = std::format("{}층 시드 {}: 상점 방 상태가 틀렸다", floorNumber, seed);
                return false;
            }
            if (plain.shopRoom != -1 || plain.bossRoom != floor.bossRoom || plain.treasureRoom != floor.treasureRoom ||
                plain.rewardCombatRoom != floor.rewardCombatRoom ||
                plain.rooms[static_cast<size_t>(floor.shopRoom)].type != game::RoomType::Combat) {
                reason = std::format("{}층 시드 {}: 상점 유무에 따라 다른 방 배정이 바뀌었다", floorNumber, seed);
                return false;
            }
            if (game::GenerateDungeonFloor(seed, withShop, floorNumber).shopRoom != floor.shopRoom) {
                reason = std::format("{}층 시드 {}: 같은 시드의 상점 자리가 다르다", floorNumber, seed);
                return false;
            }
        }
    }
    return true;
}

bool TestShopTemplateRules(std::string& reason) {
    const std::string start =
        "####################\n#..................#\n#..................#\n#..................#\n#..................#\n"
        "#.........@........#\n#..................#\n#..................#\n#..................#\n####################\n";
    const std::string treasure =
        "####################\n#..................#\n#..................#\n#..................#\n#.......P..P.......#\n"
        "#..................#\n#..................#\n#..................#\n#..................#\n####################\n";
    const std::string boss =
        "####################\n#..................#\n#..................#\n#.........B........#\n#..................#\n"
        "#..................#\n#..................#\n#..................#\n#..................#\n####################\n";
    auto room = [](std::string row3, std::string row4) {
        return "####################\n#..................#\n#..................#\n" + row3 + "\n" + row4 +
               "\n#..................#\n#..................#\n#..................#\n#..................#\n"
               "####################\n";
    };
    const std::string plainCombat = room("#..................#", "#..................#");
    struct Case {
        const char* label;
        std::string combat;
        std::string shop;
        bool ok;
    };
    const std::vector<Case> cases = {
        {"정상 상점", plainCombat, room("#.........N........#", "#.....$...$...$....#"), true},
        {"상인 없음", plainCombat, room("#..................#", "#.....$...$...$....#"), false},
        {"상인 둘", plainCombat, room("#........NN........#", "#.....$...$...$....#"), false},
        {"진열대 없음", plainCombat, room("#.........N........#", "#..................#"), false},
        {"진열대 넷", plainCombat, room("#.........N........#", "#....$..$...$..$...#"), false},
        {"전투 방의 진열대", room("#..................#", "#.........$........#"),
         room("#.........N........#", "#.....$...$...$....#"), false},
    };
    for (const Case& c : cases) {
        const game::RoomTemplateUnit units[] = {
            {"start_01.txt", start}, {"combat_01.txt", c.combat}, {"treasure_01.txt", treasure},
            {"boss_01.txt", boss},   {"shop_01.txt", c.shop},
        };
        game::RoomTemplateSet set;
        std::string err;
        if (set.LoadUnits(units, err) != c.ok) {
            reason = std::format("{}: 로드 결과가 기대와 다르다 ({})", c.label, err);
            return false;
        }
    }
    return true;
}

bool TestGoldPickupAndDrop(std::string& reason) {
    game::World world;
    if (!LoadFullWorld(world, reason)) {
        return false;
    }
    world.NewRun(7);
    world.SetGodMode(true);
    world.Step({});
    if (world.Gold() != 0) {
        reason = "새 런의 골드가 0 이 아니다";
        return false;
    }

    // 끌림 범위 밖의 동전은 그대로 있고, 안으로 들어가면 끌려와 주워진다
    const float px = world.PlayerState().x;
    const float py = world.PlayerState().y;
    const float pileX = px + game::kGoldMagnetRange + 24.0f;
    world.SpawnGold(pileX, py, 3);
    const std::vector<game::GoldPickup> before = world.GoldPickups();
    world.Step({});
    for (size_t i = 0; i < before.size(); ++i) {
        if (world.GoldPickups()[i].x != before[i].x || world.GoldPickups()[i].y != before[i].y) {
            reason = "끌림 범위 밖의 동전이 움직였다";
            return false;
        }
    }
    // 흩어진 동전이 모두 끌림 범위에 들도록 무더기 한가운데에서 범위 절반쯤 떨어져 선다
    world.SetPlayerPosition(pileX - game::kGoldMagnetRange * 0.5f, py);
    for (int i = 0; i < framework::kTickRate && world.Gold() < 3; ++i) {
        world.Step({});
    }
    if (world.Gold() != 3) {
        reason = std::format("끌려온 동전을 다 줍지 못했다 (골드 {})", world.Gold());
        return false;
    }

    // 쓰러뜨린 잡몹은 스크립트(Mob 의 Dead)에서 골드를 흘린다
    world.SetPlayerPosition(64.0f, 80.0f);
    world.Step({1.0f, 0.0f});
    const size_t coinsBefore = world.GoldPickups().size();
    world.SpawnEnemyById("Slime", 80.0f, 80.0f);
    for (int hit = 0; hit < 20 && !world.EnemyState(0).dead; ++hit) {
        world.SetPlayerPosition(65.6f, world.EnemyState(0).y);
        world.Step({1.0f, 0.0f});
        world.Step(kPressA);
        for (int w = 0; w < world.Combat().attackCooldownTicks + 2; ++w) {
            world.Step({});
        }
    }
    world.Step({});
    if (!world.EnemyState(0).dead || world.GoldPickups().size() <= coinsBefore) {
        reason = "쓰러뜨린 슬라임이 골드를 흘리지 않았다";
        return false;
    }

    // 골드는 층을 넘어가도 남고 새 런에서 0 이 된다
    world.SetGold(11);
    world.JumpToFloor(2);
    if (world.Gold() != 11 || !world.GoldPickups().empty()) {
        reason = "층을 넘어갈 때 골드가 남지 않았거나 바닥 동전이 남았다";
        return false;
    }
    world.NewRun(8);
    if (world.Gold() != 0) {
        reason = "새 런에서 골드가 0 으로 돌아가지 않았다";
        return false;
    }
    return true;
}

bool TestShopBuyThroughDialogue(std::string& reason) {
    game::World world;
    if (!LoadFullWorld(world, reason)) {
        return false;
    }
    world.NewRun(3);
    world.Step({});
    if (!EnterShop(world, reason)) {
        return false;
    }
    const game::ShopShelf* shelf = ShelfAt(world, 0);
    if (!shelf || shelf->sold || shelf->itemId.empty()) {
        reason = "0 번 진열대에 물건이 없다";
        return false;
    }
    const game::ShopItemDef* item = world.Data().FindShopItem(shelf->itemId);
    const int price = shelf->price;
    if (!item || price != game::ShopPriceOnFloor(world.Data().shop, item->price, world.Floor().floorNumber)) {
        reason = "진열대 가격이 shop.json 과 다르다";
        return false;
    }
    world.SetPlayerHp(1);
    world.SetGold(price + 4);
    const int maxHpBefore = world.PlayerState().maxHp;
    const int staminaBefore = world.PlayerState().guard.maxStamina;
    const int shieldBefore = world.PlayerState().shield;
    const float rollScaleBefore = world.PlayerState().rollCooldownScale;

    if (!OpenOffer(world, *shelf, reason)) {
        return false;
    }
    if (world.Dialogue().speaker != "Merchant") {
        reason = "말하는 이가 Merchant 가 아니다";
        return false;
    }
    // 대화 중에는 플레이어가 움직이지도 휘두르지도 않는다
    const float lockX = world.PlayerState().x;
    world.Step({1.0f, 0.0f});
    if (world.PlayerState().x != lockX || world.PlayerState().attack.visualTicks != 0) {
        reason = "대화 중에 플레이어가 움직였거나 공격했다";
        return false;
    }
    // 대사가 다 드러나기 전의 A 는 넘기지 않고 다 보이기만 한다
    world.Step(kPressA);
    if (!world.Dialogue().active || world.Dialogue().choosing ||
        world.Dialogue().revealed != world.Dialogue().textLength) {
        reason = "드러나는 중의 A 가 대사를 다 보이지 않았거나 넘겼다";
        return false;
    }
    world.Step(kPressA);
    if (!world.Dialogue().choosing || world.Dialogue().prompt.cursor != 0 || world.Dialogue().text.empty()) {
        reason = "흥정 대사 다음에 선택지(바로 앞 대사 포함)가 뜨지 않았다";
        return false;
    }
    world.Step(kPressA);
    if (world.Gold() != 4 || !ShelfAt(world, 0)->sold) {
        reason = std::format("사기가 골드·진열대에 반영되지 않았다 (골드 {})", world.Gold());
        return false;
    }
    const int expectedMaxHp = maxHpBefore + item->maxHp;
    if (world.PlayerState().maxHp != expectedMaxHp ||
        world.PlayerState().hp != std::min(expectedMaxHp, 1 + item->heal) ||
        world.PlayerState().guard.maxStamina != staminaBefore + item->guardStamina ||
        world.PlayerState().shield != std::min(world.Combat().maxShield, shieldBefore + item->shield) ||
        std::abs(world.PlayerState().rollCooldownScale - rollScaleBefore * item->rollCooldownScale) > 1e-5f) {
        reason = "산 물건의 효과가 shop.json 대로 적용되지 않았다";
        return false;
    }
    for (int i = 0; i < 4 && world.Dialogue().active; ++i) {
        AdvanceLine(world);
    }
    world.Step({});
    if (world.Dialogue().active) {
        reason = "마지막 대사를 넘긴 뒤 대화창이 닫히지 않았다";
        return false;
    }
    // 닫힌 뒤에는 다시 움직인다
    const float freeX = world.PlayerState().x;
    for (int i = 0; i < 5; ++i) {
        world.Step({1.0f, 0.0f});
    }
    if (world.PlayerState().x <= freeX) {
        reason = "대화가 끝난 뒤에도 플레이어가 움직이지 않는다";
        return false;
    }
    return true;
}

bool TestShopRefusalAndMenu(std::string& reason) {
    game::World world;
    if (!LoadFullWorld(world, reason)) {
        return false;
    }
    world.NewRun(3);
    world.Step({});
    if (!EnterShop(world, reason)) {
        return false;
    }
    const game::ShopShelf* shelf0 = ShelfAt(world, 0);
    const game::ShopShelf* shelf1 = ShelfAt(world, 1);
    if (!shelf0 || !shelf1) {
        reason = "진열대가 둘 미만이다";
        return false;
    }

    // 골드가 모자라면 사지 못하고 아무것도 바뀌지 않는다
    world.SetGold(shelf0->price - 1);
    if (!OpenOffer(world, *shelf0, reason)) {
        return false;
    }
    AdvanceLine(world);
    world.Step(kPressA);  // "Buy it"
    if (world.Gold() != shelf0->price - 1 || shelf0->sold) {
        reason = "골드가 모자란데 샀다";
        return false;
    }
    if (world.Dialogue().text.find("short") == std::string::npos) {
        reason = "모자란 골드를 알리는 대사가 아니다: " + world.Dialogue().text;
        return false;
    }
    for (int i = 0; i < 4 && world.Dialogue().active; ++i) {
        AdvanceLine(world);
    }
    world.Step({});

    // 0 번을 판 뒤 말을 걸어 물건 목록을 열면 0 번은 숨긴 선택지라 커서가 1 번에서 시작한다
    world.SetGold(shelf0->price);
    if (!OpenOffer(world, *shelf0, reason)) {
        return false;
    }
    AdvanceLine(world);
    world.Step(kPressA);
    for (int i = 0; i < 4 && world.Dialogue().active; ++i) {
        AdvanceLine(world);
    }
    world.Step({});
    if (!shelf0->sold) {
        reason = "0 번 진열대를 사지 못했다";
        return false;
    }
    // 진열대에서 떨어진 상인 옆에 서서 말을 건다
    float npcX = 0.0f;
    float npcY = 0.0f;
    for (const game::Npc& npc : world.Npcs()) {
        npcX = npc.x;
        npcY = npc.y;
    }
    world.SetPlayerPosition(npcX - 19.2f, npcY);
    if (world.NearbyShopShelf() != nullptr || world.NearbyNpc() == nullptr) {
        reason = "진열대와 떨어져 상인에게만 닿는 자리를 찾지 못했다";
        return false;
    }
    world.Step(kPressA);
    if (!WaitDialogueOpen(world)) {
        reason = "상인에게 말을 걸어도 대화창이 뜨지 않았다";
        return false;
    }
    AdvanceLine(world);  // 인사
    if (!world.Dialogue().choosing || world.Dialogue().prompt.cursor != 0) {
        reason = "인사 뒤에 메뉴 선택지가 뜨지 않았다";
        return false;
    }
    world.Step(kPressA);  // "Show me your wares"
    if (!world.Dialogue().choosing || world.Dialogue().prompt.options.size() != 4 || !world.Dialogue().prompt.options[0].empty() ||
        world.Dialogue().prompt.cursor != 1) {
        reason = "물건 목록에서 팔린 0 번이 숨겨지지 않았거나 커서가 1 번이 아니다";
        return false;
    }
    // 위로 한 번 누르면 숨긴 0 번을 건너뛰고 맨 아래(Never mind)로 돈다
    world.Step({0.0f, 0.0f});
    world.Step({0.0f, -1.0f});
    if (world.Dialogue().prompt.cursor != 3) {
        reason = std::format("위 입력이 숨긴 선택지를 건너뛰어 맨 아래로 돌지 않았다 (커서 {})", world.Dialogue().prompt.cursor);
        return false;
    }
    return true;
}

// 터치 탭으로 선택지 고르기: 탭한 줄(숨긴 선택지는 건너뛴 보이는 줄)로 답하고, 선택지 상자 밖 탭은 지금 커서로 답하지 않고 버린다.
// 캔버스 크기와 글자 폭은 자리 잡기용이다(앱은 가상 해상도와 raylib MeasureText 를 쓴다)
bool TestDialogueChoiceTap(std::string& reason) {
    constexpr int kW = 320;
    constexpr int kH = 180;
    auto measure = [](const char* text, int size) { return static_cast<int>(std::strlen(text)) * size / 2; };
    using Layout = game::DialogueLayout;
    auto rowY = [](const Layout& l, int row) {
        return static_cast<float>(l.choiceY + Layout::kChoicePadTop + row * Layout::kLineH) + Layout::kLineH * 0.5f;
    };

    // 줄과 인자 자리: 숨긴 0 번을 건너뛰고 보이는 줄 순서대로다. 상자 위아래 여백은 가까운 줄, 상자 밖은 -1
    game::DialogueState menu;
    menu.active = true;
    menu.choosing = true;
    menu.text = "Hello";
    menu.prompt.Ask({"", "Second", "Third"});
    const Layout l = game::ComputeDialogueLayout(menu, kW, kH, measure);
    const float midX = static_cast<float>(l.choiceX) + static_cast<float>(l.choiceW) * 0.5f;
    if (l.visibleChoices != 2 || game::DialogueChoiceAt(menu, kW, kH, midX, rowY(l, 0), measure) != 1 ||
        game::DialogueChoiceAt(menu, kW, kH, midX, rowY(l, 1), measure) != 2) {
        reason = "선택지 줄이 숨긴 선택지를 건너뛴 인자 자리로 이어지지 않는다";
        return false;
    }
    if (game::DialogueChoiceAt(menu, kW, kH, midX, static_cast<float>(l.choiceY), measure) != 1 ||
        game::DialogueChoiceAt(menu, kW, kH, midX, static_cast<float>(l.choiceY + l.choiceH) - 0.5f, measure) != 2) {
        reason = "선택지 상자 위아래 여백이 가까운 줄로 이어지지 않는다";
        return false;
    }
    if (game::DialogueChoiceAt(menu, kW, kH, static_cast<float>(l.choiceX) - 0.5f, rowY(l, 0), measure) != -1 ||
        game::DialogueChoiceAt(menu, kW, kH, midX, static_cast<float>(l.choiceY + l.choiceH), measure) != -1) {
        reason = "선택지 상자 밖 자리가 선택지로 이어졌다";
        return false;
    }

    // 상인 흥정: 상자 밖 탭은 버리고, 둘째 줄(거절) 탭은 사지 않고 답하며, 첫 줄 탭은 산다
    game::World world;
    if (!LoadFullWorld(world, reason)) {
        return false;
    }
    world.NewRun(3);
    world.Step({});
    if (!EnterShop(world, reason)) {
        return false;
    }
    const game::ShopShelf* shelf = ShelfAt(world, 0);
    if (!shelf || shelf->sold) {
        reason = "0 번 진열대에 물건이 없다";
        return false;
    }
    const int price = shelf->price;
    world.SetGold(price);
    // 탭은 앱에서 Action 누름으로도 들어온다
    auto tapAt = [&](float x, float y) {
        framework::InputState tap;
        tap.tapped = true;
        tap.tapX = x;
        tap.tapY = y;
        game::Input in = kPressA;
        game::ApplyDialogueTap(world.Dialogue(), kW, kH, tap, in, measure);
        world.Step(in);
    };
    auto openOfferChoice = [&]() {
        if (!OpenOffer(world, *ShelfAt(world, 0), reason)) {
            return false;
        }
        AdvanceLine(world);
        if (!world.Dialogue().choosing || world.Dialogue().prompt.options.size() != 2) {
            reason = "흥정 대사 다음에 사기·거절 선택지가 뜨지 않았다";
            return false;
        }
        return true;
    };
    if (!openOfferChoice()) {
        return false;
    }
    Layout offer = game::ComputeDialogueLayout(world.Dialogue(), kW, kH, measure);
    tapAt(static_cast<float>(offer.choiceX) - 1.0f, rowY(offer, 0));
    if (!world.Dialogue().choosing || world.Dialogue().prompt.answered || world.Gold() != price) {
        reason = "선택지 상자 밖 탭이 지금 커서로 답했다";
        return false;
    }
    tapAt(static_cast<float>(offer.choiceX + 1), rowY(offer, 1));
    if (world.Dialogue().active && world.Dialogue().choosing && !world.Dialogue().prompt.answered) {
        reason = "거절 줄을 탭했는데 답하지 않았다";
        return false;
    }
    if (world.Gold() != price || ShelfAt(world, 0)->sold) {
        reason = "거절 줄을 탭했는데 샀다";
        return false;
    }
    for (int i = 0; i < 4 && world.Dialogue().active; ++i) {
        AdvanceLine(world);
    }
    world.Step({});
    if (world.Dialogue().active) {
        reason = "거절한 뒤 대화창이 닫히지 않았다";
        return false;
    }
    if (!openOfferChoice()) {
        return false;
    }
    offer = game::ComputeDialogueLayout(world.Dialogue(), kW, kH, measure);
    tapAt(static_cast<float>(offer.choiceX + offer.choiceW - 1), rowY(offer, 0));
    if (world.Gold() != 0 || !ShelfAt(world, 0)->sold) {
        reason = std::format("사기 줄을 탭했는데 사지 않았다 (골드 {})", world.Gold());
        return false;
    }
    return true;
}

bool TestDialogueClosesWhenSpeakerLeaves(std::string& reason) {
    game::World world;
    if (!LoadFullWorld(world, reason)) {
        return false;
    }
    world.NewRun(3);
    world.Step({});
    if (!EnterShop(world, reason)) {
        return false;
    }
    if (!OpenOffer(world, *ShelfAt(world, 0), reason)) {
        return false;
    }
    // 상인 스크립트가 없어지면(방을 옮김) 기다리던 대사가 끊기며 대화창이 닫힌다
    world.TeleportToRoom(world.Floor().startRoom);
    if (world.Dialogue().active || !world.Npcs().Empty()) {
        reason = "말하던 상인이 사라졌는데 대화창이 남았다";
        return false;
    }
    return true;
}

// shop.json 의 물건마다 그 물건이 1층 상점에 오르는 시드를 찾아 사 보고, 효과가 필드대로 적용되는지 본다.
// 방어막은 최대치 바로 아래에서 사서 combat.json drops.maxShield 에서 멈추는지도 본다. 잘못된 shop.json 은 거부한다
bool TestShopItemEffects(std::string& reason) {
    game::World world;
    if (!LoadFullWorld(world, reason)) {
        return false;
    }
    const int maxShield = world.Combat().maxShield;
    for (const game::ShopItemDef& item : world.Data().shop.items) {
        int slot = -1;
        for (uint64_t seed = 1; seed <= 200 && slot < 0; ++seed) {
            world.NewRun(seed);
            for (const game::ShopShelf& shelf : world.ShopShelves()) {
                if (shelf.itemId == item.id) {
                    slot = shelf.slot;
                }
            }
        }
        if (slot < 0) {
            reason = item.id + " 이(가) 시드 200 개 안에서 한 번도 진열되지 않았다";
            return false;
        }
        world.Step({});
        if (!EnterShop(world, reason)) {
            return false;
        }
        world.SetGodMode(true);
        if (maxShield > 0) {
            const float px = world.PlayerState().x;
            const float py = world.PlayerState().y;
            for (int i = 0; i < maxShield - 1; ++i) {
                world.SpawnDrop(game::DropKind::ShieldHeart, px, py);
            }
            for (int i = 0; i < framework::kTickRate * 2 && world.PlayerState().shield < maxShield - 1; ++i) {
                world.Step({});
            }
            if (world.PlayerState().shield != maxShield - 1) {
                reason = std::format("{}: 사기 전 방어막을 최대치 바로 아래로 채우지 못했다 ({})", item.id,
                                     world.PlayerState().shield);
                return false;
            }
        }
        world.SetPlayerHp(1);
        const game::Player before = world.PlayerState();
        const int price = ShelfAt(world, slot)->price;
        world.SetGold(price);
        if (world.BuyShopItem(slot) != game::BuyResult::Bought) {
            reason = item.id + " 을(를) 사지 못했다";
            return false;
        }
        const game::Player& after = world.PlayerState();
        const int expectedMaxHp = before.maxHp + item.maxHp;
        if (world.Gold() != 0 || after.maxHp != expectedMaxHp || after.hp != std::min(expectedMaxHp, 1 + item.heal) ||
            after.guard.maxStamina != before.guard.maxStamina + item.guardStamina ||
            after.shield != std::min(maxShield, before.shield + item.shield) ||
            std::abs(after.rollCooldownScale - before.rollCooldownScale * item.rollCooldownScale) > 1e-5f) {
            reason = std::format("{}: 효과가 shop.json 대로 적용되지 않았다 (최대 체력 {} 체력 {} 방어막 {} 구르기 배율 {:.3f})",
                                 item.id, after.maxHp, after.hp, after.shield, after.rollCooldownScale);
            return false;
        }
    }

    struct BadCase {
        const char* content;
        const char* label;
    };
    const BadCase bad[] = {
        {"{\"items\":[{\"id\":\"X\",\"name\":\"x\",\"shield\":-1}]}", "음수 shield"},
        {"{\"items\":[{\"id\":\"X\",\"name\":\"x\",\"rollCooldownScale\":0}]}", "0 인 rollCooldownScale"},
        {"{\"floorPriceStep\":-0.1,\"items\":[]}", "음수 floorPriceStep"},
    };
    for (const BadCase& c : bad) {
        std::array<game::GameDataUnit, 1> units = {{{"shop.json", c.content}}};
        std::string err;
        if (world.LoadDataUnits(units, err) || err.rfind("shop.json:", 0) != 0) {
            reason = std::format("{} 이 든 shop.json 이 거부되지 않았다 ({})", c.label, err);
            return false;
        }
    }
    return true;
}

// 상점 경제의 불변식. 층마다 진열대 가격은 ShopPriceOnFloor(1층 가격)이고, 시드 평균으로
// (1) 첫 상점까지 버는 골드로 그 상점의 가장 싼 진열대 하나는 산다
// (2) 한 층을 다 돌아 버는 골드로는 그 층 상점을 다 사지 못한다
// (3) 1층 상점을 건너뛰고 모으면 2층 상점의 유물을 산다.
// 골드는 적 스크립트의 _goldDrop 과 항아리·해골 더미를 실제로 깨서 나온 동전으로 재고, 가격은 Data/shop.json 에서 계산한다
bool TestShopEconomy(std::string& reason) {
    game::World world;
    if (!LoadFullWorld(world, reason)) {
        return false;
    }
    const game::ShopConfig& shop = world.Data().shop;
    constexpr int kSeeds = 12;
    struct FloorTotals {
        int preShop = 0;
        int fullClear = 0;
        int stock = 0;
        int cheapest = 0;
    };
    std::array<FloorTotals, game::kMaxFloors + 1> totals{};
    // 가진 골드와 바닥에 남은 동전의 합. 동전이 끌려와 주워져도 값이 그대로다
    auto goldInPlay = [](const game::World& w) {
        int sum = w.Gold();
        for (const game::GoldPickup& coin : w.GoldPickups()) {
            sum += coin.taken ? 0 : coin.amount;
        }
        return sum;
    };

    for (int floorNo = 1; floorNo <= game::kMaxFloors; ++floorNo) {
        FloorTotals& total = totals[static_cast<size_t>(floorNo)];
        for (int seed = 1; seed <= kSeeds; ++seed) {
            world.NewRun(static_cast<uint64_t>(seed));
            if (floorNo > 1 && !world.JumpToFloor(floorNo)) {
                reason = std::format("{}층으로 넘어가지 못했다", floorNo);
                return false;
            }
            world.SetGodMode(true);
            if (world.Floor().shopRoom < 0 || world.ShopShelves().empty()) {
                reason = std::format("{}층 시드 {}: 상점 진열대가 없다", floorNo, seed);
                return false;
            }
            int cheapest = INT_MAX;
            for (const game::ShopShelf& shelf : world.ShopShelves()) {
                const game::ShopItemDef* item = world.Data().FindShopItem(shelf.itemId);
                const int base = shelf.itemId.empty() ? shop.relicPrice : (item ? item->price : 0);
                if (shelf.price != game::ShopPriceOnFloor(shop, base, floorNo)) {
                    reason = std::format("{}층 시드 {}: {}번 진열대 가격 {} 이 shop.json 의 층 가격과 다르다", floorNo, seed,
                                         shelf.slot, shelf.price);
                    return false;
                }
                total.stock += shelf.price;
                cheapest = std::min(cheapest, shelf.price);
            }
            total.cheapest += cheapest;

            const int shopDepth = world.Floor().rooms[static_cast<size_t>(world.Floor().shopRoom)].depth;
            const std::vector<game::DungeonRoom> rooms = world.Floor().rooms;
            for (const game::DungeonRoom& r : rooms) {
                world.TeleportToRoom(r.index);
                int roomGold = 0;
                if (r.type == game::RoomType::Combat || r.type == game::RoomType::Boss) {
                    for (int i = 0; i < framework::kTickRate * 6 && world.AliveEnemyCount() == 0; ++i) {
                        world.Step({});
                    }
                    world.Step({});
                    for (size_t e = 0; e < world.Enemies().Size(); ++e) {
                        const game::Enemy& enemy = world.EnemyState(e);
                        if (enemy.dead || enemy.instance < 0) {
                            continue;
                        }
                        const std::optional<loom::Value> drop = world.ScriptScheduler()->GetField(enemy.instance, "_goldDrop");
                        roomGold += drop ? static_cast<int>(drop->AsDouble()) : 0;
                    }
                    world.KillAllEnemies();
                }
                const int before = goldInPlay(world);
                const game::DungeonRoom& live = world.CurrentRoom();
                for (int ty = 0; ty < live.height; ++ty) {
                    for (int tx = 0; tx < live.width; ++tx) {
                        if (game::IsBreakableTile(live.TileAt(tx, ty))) {
                            world.BreakTile(tx, ty);
                        }
                    }
                }
                for (int i = 0; i < 3; ++i) {
                    world.Step({});
                }
                roomGold += goldInPlay(world) - before;
                total.fullClear += roomGold;
                total.preShop += r.depth < shopDepth ? roomGold : 0;
            }
        }
        const double avg = 1.0 / kSeeds;
        if (total.preShop < total.cheapest) {
            reason = std::format("{}층: 첫 상점까지 버는 골드 평균 {:.1f} 로 가장 싼 진열대 평균 {:.1f} 를 사지 못한다", floorNo,
                                 total.preShop * avg, total.cheapest * avg);
            return false;
        }
        if (total.fullClear >= total.stock) {
            reason = std::format("{}층: 한 층을 다 돌아 버는 골드 평균 {:.1f} 로 상점 전체 평균 {:.1f} 를 다 산다", floorNo,
                                 total.fullClear * avg, total.stock * avg);
            return false;
        }
    }
    const int floor2Relic = game::ShopPriceOnFloor(shop, shop.relicPrice, 2);
    if (game::kMaxFloors >= 2 && totals[1].fullClear + totals[2].preShop < floor2Relic * kSeeds) {
        reason = std::format("1층 상점을 건너뛰고 모은 골드 평균 {:.1f} 로 2층 유물 {} 을 사지 못한다",
                             (totals[1].fullClear + totals[2].preShop) / static_cast<double>(kSeeds), floor2Relic);
        return false;
    }
    return true;
}

}  // namespace

void RunGameShopTests(int& passed, int& failed) {
    RunTest("Game/shop_generation", TestShopGeneration, passed, failed);
    RunTest("Game/shop_template_rules", TestShopTemplateRules, passed, failed);
    RunTest("Game/gold_pickup_and_drop", TestGoldPickupAndDrop, passed, failed);
    RunTest("Game/shop_buy_through_dialogue", TestShopBuyThroughDialogue, passed, failed);
    RunTest("Game/shop_refusal_and_menu", TestShopRefusalAndMenu, passed, failed);
    RunTest("Game/shop_item_effects", TestShopItemEffects, passed, failed);
    RunTest("Game/shop_economy", TestShopEconomy, passed, failed);
    RunTest("Game/dialogue_choice_tap", TestDialogueChoiceTap, passed, failed);
    RunTest("Game/dialogue_closes_when_speaker_leaves", TestDialogueClosesWhenSpeakerLeaves, passed, failed);
}
