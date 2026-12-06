// 상점·골드·대화. 상점 진열대 채우기와 사기, 바닥 골드, 상인 NPC, 대화창(WaitSay·WaitChoose)과 그 바인딩을 맡는다

#include "WorldInternal.h"

#include <algorithm>
#include <cmath>

#include "Loom/StdLib.h"

namespace game {
using namespace detail;

namespace {

// UTF-8 문자열의 코드포인트 수. 이어지는 바이트(10xxxxxx)는 세지 않는다
int CountCodepoints(std::string_view text) {
    int count = 0;
    for (unsigned char c : text) {
        if ((c & 0xC0) != 0x80) {
            count++;
        }
    }
    return count;
}

// 선택지에서 from 다음(step 방향)의 보이는 선택지. 끝에서 반대쪽 끝으로 돈다. 보이는 것이 없으면 from
int StepVisibleOption(const std::vector<std::string>& options, int from, int step) {
    const int n = static_cast<int>(options.size());
    for (int i = 1; i <= n; ++i) {
        int idx = ((from + step * i) % n + n) % n;
        if (!options[static_cast<size_t>(idx)].empty()) {
            return idx;
        }
    }
    return from;
}

}  // namespace

void World::PopulateShops() {
    shopShelves_.clear();
    if (floor_.shopRoom < 0 || static_cast<size_t>(floor_.shopRoom) >= floor_.rooms.size()) {
        return;
    }
    const DungeonRoom& room = floor_.rooms[static_cast<size_t>(floor_.shopRoom)];
    const uint64_t roomSeed = floor_.seed ^ (static_cast<uint64_t>(room.index + 1) * 0x9E3779B97F4A7C15ULL);
    for (size_t i = 0; i < room.shopShelves.size(); ++i) {
        ShopShelf shelf;
        shelf.roomIndex = room.index;
        shelf.tx = room.shopShelves[i].x;
        shelf.ty = room.shopShelves[i].y;
        shelf.slot = static_cast<int>(i);
        std::vector<std::string> candidates;
        for (const ShopItemDef& item : data_.shop.items) {
            if (item.shelf == shelf.slot) {
                candidates.push_back(item.id);
            }
        }
        if (!candidates.empty()) {
            ShuffleDeterministic(candidates, roomSeed + i);
            shelf.itemId = candidates.front();
            shelf.price = ShopPriceOnFloor(data_.shop, data_.FindShopItem(shelf.itemId)->price, floor_.floorNumber);
        } else {
            shelf.price = ShopPriceOnFloor(data_.shop, data_.shop.relicPrice, floor_.floorNumber);
        }
        shopShelves_.push_back(std::move(shelf));
    }
    RestockOwnedRelics();
}

void World::RefreshShops() {
    std::vector<int> soldSlots;
    for (const ShopShelf& shelf : shopShelves_) {
        if (shelf.sold) {
            soldSlots.push_back(shelf.slot);
        }
    }
    PopulateShops();
    for (ShopShelf& shelf : shopShelves_) {
        if (std::find(soldSlots.begin(), soldSlots.end(), shelf.slot) != soldSlots.end()) {
            shelf.sold = true;
        }
    }
}

// 유물 진열대마다 아직 없는 유물을 하나씩 올린다. 다른 진열대에 이미 오른 유물은 고르지 않는다.
// 후보는 데이터 순서를 층·방 시드로 섞은 것이라 같은 상태면 같은 유물이 오른다. 남은 유물이 없으면 그 진열대는 팔린 것으로 둔다
void World::RestockOwnedRelics() {
    std::vector<std::string> offered;
    for (const ShopShelf& shelf : shopShelves_) {
        if (shelf.itemId.empty() && !shelf.sold && !shelf.relicId.empty() && !HasRelic(shelf.relicId)) {
            offered.push_back(shelf.relicId);
        }
    }
    for (ShopShelf& shelf : shopShelves_) {
        if (!shelf.itemId.empty() || shelf.sold || (!shelf.relicId.empty() && !HasRelic(shelf.relicId))) {
            continue;
        }
        std::vector<std::string> pool;
        for (const RelicDef& r : data_.relics) {
            if (!HasRelic(r.id) && IsUnlocked(r.id) && std::find(offered.begin(), offered.end(), r.id) == offered.end()) {
                pool.push_back(r.id);
            }
        }
        if (pool.empty()) {
            shelf.relicId.clear();
            shelf.sold = true;
            continue;
        }
        ShuffleDeterministic(pool, floor_.seed ^ (static_cast<uint64_t>(shelf.roomIndex + 31) * 0x9E3779B97F4A7C15ULL) ^
                                       static_cast<uint64_t>(shelf.slot));
        shelf.relicId = pool.front();
        offered.push_back(shelf.relicId);
    }
}

std::string_view World::ShopShelfName(const ShopShelf& shelf) const {
    if (!shelf.itemId.empty()) {
        const ShopItemDef* item = data_.FindShopItem(shelf.itemId);
        return item ? std::string_view(item->name) : std::string_view(shelf.itemId);
    }
    const RelicDef* relic = data_.FindRelic(shelf.relicId);
    return relic ? std::string_view(relic->name) : std::string_view(shelf.relicId);
}

const ShopShelf* World::NearbyShopShelf() const {
    const ShopShelf* best = nullptr;
    float bestDist = kRelicPickupRange;
    for (const ShopShelf& shelf : shopShelves_) {
        if (shelf.roomIndex != currentRoomIndex_ || shelf.sold) {
            continue;
        }
        float d = Distance(player_.x, player_.y, static_cast<float>(shelf.tx) + 0.5f, static_cast<float>(shelf.ty) + 0.5f);
        if (d <= bestDist) {
            bestDist = d;
            best = &shelf;
        }
    }
    return best;
}

BuyResult World::BuyShopItem(int slot) {
    ShopShelf* shelf = nullptr;
    for (ShopShelf& s : shopShelves_) {
        if (s.roomIndex == currentRoomIndex_ && s.slot == slot) {
            shelf = &s;
        }
    }
    if (!shelf || shelf->sold) {
        return BuyResult::SoldOut;
    }
    if (player_.gold < shelf->price) {
        return BuyResult::NotEnoughGold;
    }
    if (shelf->itemId.empty()) {
        if (!GrantRelic(shelf->relicId)) {
            return BuyResult::CannotCarry;
        }
    } else {
        const ShopItemDef* item = data_.FindShopItem(shelf->itemId);
        if (!item) {
            return BuyResult::SoldOut;
        }
        player_.maxHp += item->maxHp;
        player_.hp = std::min(player_.maxHp, player_.hp + item->heal);
        player_.guard.maxStamina += item->guardStamina;
        player_.guard.stamina += item->guardStamina;
        player_.shield = std::min(data_.combat.maxShield, player_.shield + item->shield);
        player_.rollCooldownScale *= item->rollCooldownScale;
        PushLog("Bought: " + item->name);
    }
    player_.gold -= shelf->price;
    shelf->sold = true;
    EmitSfx(SfxId::RelicPickup);
    return BuyResult::Bought;
}

void World::SpawnGold(float x, float y, int amount) {
    if (amount <= 0 || currentRoomIndex_ < 0) {
        return;
    }
    // 첫 닢은 제자리, 나머지는 황금각으로 돌며 조금씩 멀어지게 놓아 겹치지 않게 한다
    constexpr float kGoldenAngle = 2.39996323f;
    for (int i = 0; i < amount; ++i) {
        float r = i == 0 ? 0.0f : 0.22f + 0.08f * std::sqrt(static_cast<float>(i));
        float cx = x + std::cos(kGoldenAngle * static_cast<float>(i)) * r;
        float cy = y + std::sin(kGoldenAngle * static_cast<float>(i)) * r;
        if (CollidesCircleWithMap(cx, cy, 0.15f)) {
            cx = x;
            cy = y;
        }
        goldPickups_.push_back({currentRoomIndex_, cx, cy, 1, false});
    }
}

void World::UpdateGoldPickups() {
    if (player_.hp <= 0) {
        return;
    }
    for (GoldPickup& coin : goldPickups_) {
        if (coin.taken || coin.roomIndex != currentRoomIndex_) {
            continue;
        }
        float d = Distance(coin.x, coin.y, player_.x, player_.y);
        if (d <= kGoldPickupRange) {
            coin.taken = true;
            player_.gold += coin.amount;
            EmitSfx(SfxId::CoinPickup);
        } else if (d <= kGoldMagnetRange) {
            float step = std::min(d, kGoldMagnetSpeed * kDt);
            coin.x += (player_.x - coin.x) / d * step;
            coin.y += (player_.y - coin.y) / d * step;
        }
    }
}

void World::SpawnRoomNpcs() {
    auto* sched = runtime_.Scheduler();
    const DungeonRoom& room = CurrentRoom();
    if (!sched || room.type != RoomType::Shop || !HasScript("Shopkeeper")) {
        return;
    }
    for (const TileCoord& spot : room.npcSpawns) {
        Npc npc;
        npc.x = static_cast<float>(spot.x) + 0.5f;
        npc.y = static_cast<float>(spot.y) + 0.5f;
        npcs_.Spawn(*sched, "Shopkeeper", {}, npc);
    }
}

const Npc* World::NearbyNpc() const {
    const Npc* best = nullptr;
    float bestDist = kNpcTalkRange;
    for (const Npc& npc : npcs_) {
        float d = Distance(player_.x, player_.y, npc.x, npc.y);
        if (d <= bestDist) {
            bestDist = d;
            best = &npc;
        }
    }
    return best;
}

bool World::TryShopInteract() {
    auto* sched = runtime_.Scheduler();
    if (!sched || dialogue_.active) {
        return false;
    }
    // 진열대 흥정은 방의 첫 상인이 맡는다
    const Npc* keeper = nullptr;
    for (const Npc& npc : npcs_) {
        if (!keeper) {
            keeper = &npc;
        }
    }
    if (const ShopShelf* shelf = NearbyShopShelf(); shelf && keeper) {
        const loom::Value slot = loom::Value::Int(shelf->slot);
        return sched->SendEvent(sched->HandleOf(keeper->instance), "Browse", std::span(&slot, 1)).status ==
               loom::SendStatus::Queued;
    }
    if (const Npc* npc = NearbyNpc()) {
        return sched->SendEvent(sched->HandleOf(npc->instance), "Talk", {}).status == loom::SendStatus::Queued;
    }
    return false;
}

void World::ResolveNpcOverlap() {
    for (const Npc& npc : npcs_) {
        float dx = player_.x - npc.x;
        float dy = player_.y - npc.y;
        float d = std::sqrt(dx * dx + dy * dy);
        float minDist = npc.radius + player_.radius;
        if (d >= minDist) {
            continue;
        }
        // 정확히 겹치면 아래(상인 앞)로 민다
        float nx = d > 1e-4f ? dx / d : 0.0f;
        float ny = d > 1e-4f ? dy / d : 1.0f;
        TryMove(player_.x, player_.y, player_.radius, nx * (minDist - d), ny * (minDist - d));
    }
}

uint64_t World::OpenDialogueLine(std::string speaker, std::string text) {
    dialogue_.active = true;
    dialogue_.choosing = false;
    dialogue_.speaker = std::move(speaker);
    dialogue_.text = std::move(text);
    dialogue_.textLength = CountCodepoints(dialogue_.text);
    dialogue_.revealed = 0;
    dialogue_.options.clear();
    dialogue_.cursor = 0;
    dialogue_.answered = false;
    return ++dialogue_.serial;
}

uint64_t World::OpenDialogueChoice(std::vector<std::string> options) {
    dialogue_.active = true;
    dialogue_.choosing = true;
    dialogue_.options = std::move(options);
    dialogue_.cursor = StepVisibleOption(dialogue_.options, -1, 1);
    dialogue_.navPrev = 2;
    dialogue_.answered = false;
    return ++dialogue_.serial;
}

void World::CloseDialogue() {
    const uint64_t serial = dialogue_.serial;
    dialogue_ = {};
    dialogue_.serial = serial;
}

void World::StepDialogueInput(const Input& input) {
    if (dialogue_.answered) {
        return;
    }
    if (!dialogue_.choosing && dialogue_.revealed < dialogue_.textLength) {
        dialogue_.revealed = input.attack ? dialogue_.textLength : dialogue_.revealed + 1;
        return;
    }
    if (dialogue_.choosing) {
        const int nav = input.moveY < -0.5f ? -1 : (input.moveY > 0.5f ? 1 : 0);
        if (dialogue_.navPrev != 2 && nav != 0 && nav != dialogue_.navPrev) {
            dialogue_.cursor = StepVisibleOption(dialogue_.options, dialogue_.cursor, nav);
        }
        dialogue_.navPrev = nav;
    }
    if (input.attack) {
        dialogue_.answered = true;
        EmitSfx(SfxId::DialogueAdvance);
    }
}

void World::CloseAnsweredDialogue() {
    if (dialogue_.active && dialogue_.answered) {
        CloseDialogue();
    }
}

void World::RegisterShopHost() {
    auto& host = runtime_.Host();

    // 대사를 띄우고 플레이어가 A 로 넘길 때까지 멈춘다. 대사는 Log 처럼 {0} 자리에 인자를 넣는다.
    // 다른 질문이 대화창을 차지하면(동시에 두 스크립트가 말할 때) 기다리지 않고 끝난다
    loom::HostFunction say{
        "WaitSay",
        {loom::HostType::String, loom::HostType::String, loom::HostType::Any},
        true,
        std::nullopt,
        [this](loom::HostCall& call) -> std::optional<std::string> {
            std::string line;
            if (auto err = loom::FormatValues(call.strings.Get(call.args[1].stringId), call.args.subspan(2),
                                              call.strings, line)) {
                return err;
            }
            const uint64_t serial = OpenDialogueLine(call.strings.GetString(call.args[0].stringId), std::move(line));
            call.waitUntil = [this, serial](loom::Value&) {
                return dialogue_.serial != serial || dialogue_.answered;
            };
            call.onCancel = [this, serial]() {
                if (dialogue_.serial == serial) {
                    CloseDialogue();
                }
            };
            return std::nullopt;
        },
    };
    say.waits = true;
    say.formatParam = 1;
    host.Add(std::move(say));

    // 선택지를 띄우고 플레이어가 고를 때까지 멈춘 뒤 고른 선택지의 인자 자리(0 부터)를 돌려준다.
    // 빈 문자열은 숨긴 선택지라 번호는 숨겨도 바뀌지 않는다. 다른 질문에 밀려나면 -1
    loom::HostFunction choose{
        "WaitChoose",
        {loom::HostType::String},
        true,
        loom::HostType::Int,
        [this](loom::HostCall& call) -> std::optional<std::string> {
            std::vector<std::string> options;
            bool anyVisible = false;
            for (const loom::Value& option : call.args) {
                options.push_back(call.strings.GetString(option.stringId));
                anyVisible = anyVisible || !options.back().empty();
            }
            if (!anyVisible) {
                return "보여 줄 선택지가 없다(모두 숨겼다)";
            }
            const uint64_t serial = OpenDialogueChoice(std::move(options));
            call.waitUntil = [this, serial](loom::Value& result) {
                if (dialogue_.serial != serial) {
                    result = loom::Value::Int(-1);
                    return true;
                }
                if (!dialogue_.answered) {
                    return false;
                }
                result = loom::Value::Int(dialogue_.cursor);
                return true;
            };
            call.onCancel = [this, serial]() {
                if (dialogue_.serial == serial) {
                    CloseDialogue();
                }
            };
            return std::nullopt;
        },
    };
    choose.waits = true;
    host.Add(std::move(choose));

    host.Bind("PlayerGold", [this]() -> int64_t { return player_.gold; });
    host.Bind("SpawnGold", [this](loom::Vec2 pos, int64_t amount) { SpawnGold(pos.x, pos.y, static_cast<int>(amount)); });
    framework::BindSelf(host, "DropGold", enemies_, [this](Enemy& enemy, int64_t amount) {
        SpawnGold(enemy.x, enemy.y, static_cast<int>(amount));
    });

    auto shelfAt = [this](int64_t slot) -> const ShopShelf* {
        for (const ShopShelf& s : shopShelves_) {
            if (s.roomIndex == currentRoomIndex_ && s.slot == slot) {
                return &s;
            }
        }
        return nullptr;
    };
    host.Bind("ShopShelfCount", [this]() -> int64_t {
        return static_cast<int64_t>(std::count_if(shopShelves_.begin(), shopShelves_.end(),
                                                  [this](const ShopShelf& s) { return s.roomIndex == currentRoomIndex_; }));
    });
    host.Bind("ShopItemName", [this, shelfAt](int64_t slot) -> std::string {
        const ShopShelf* s = shelfAt(slot);
        return s ? std::string(ShopShelfName(*s)) : std::string();
    });
    host.Bind("ShopItemPrice", [shelfAt](int64_t slot) -> int64_t {
        const ShopShelf* s = shelfAt(slot);
        return s ? s->price : 0;
    });
    host.Bind("IsShopItemSold", [shelfAt](int64_t slot) -> bool {
        const ShopShelf* s = shelfAt(slot);
        return !s || s->sold;
    });
    // 선택지에 바로 넘기는 "이름 - 가격G". 없거나 팔린 진열대는 빈 문자열(숨긴 선택지)이다
    host.Bind("ShopItemLabel", [this, shelfAt](int64_t slot) -> std::string {
        const ShopShelf* s = shelfAt(slot);
        if (!s || s->sold) {
            return {};
        }
        return std::string(ShopShelfName(*s)) + " - " + std::to_string(s->price) + "G";
    });
    host.Enum("BuyResult", {
        {"Bought", BuyResult::Bought},
        {"NotEnoughGold", BuyResult::NotEnoughGold},
        {"SoldOut", BuyResult::SoldOut},
        {"CannotCarry", BuyResult::CannotCarry},
    });
    host.Bind("BuyShopItem", [this](int64_t slot) -> int64_t {
        return static_cast<int64_t>(BuyShopItem(static_cast<int>(slot)));
    });

    // 해금 제단(Altar.loom). index 는 UnlockAltars() 의 번호이고, 없는 번호면 빈 이름·0·NotAvailable 이다
    auto altarDef = [this](int64_t index) -> const UnlockDef* {
        if (index < 0 || static_cast<size_t>(index) >= unlockAltars_.size()) {
            return nullptr;
        }
        return data_.FindUnlock(unlockAltars_[static_cast<size_t>(index)].unlockId);
    };
    host.Bind("UnlockAltarName", [this, altarDef](int64_t index) -> std::string {
        const UnlockDef* def = altarDef(index);
        return def ? std::string(data_.UnlockName(*def)) : std::string();
    });
    host.Bind("UnlockAltarCost", [altarDef](int64_t index) -> int64_t {
        const UnlockDef* def = altarDef(index);
        return def ? def->cost : 0;
    });
    host.Bind("MetaShards", [this]() -> int64_t { return meta_.shards; });
    host.Enum("UnlockResult", {
        {"Unlocked", UnlockResult::Unlocked},
        {"NotEnoughShards", UnlockResult::NotEnoughShards},
        {"NotAvailable", UnlockResult::NotAvailable},
    });
    // 해금하면 제단 목록이 다시 만들어지므로 번호는 그 전에 읽은 것만 믿는다
    host.Bind("UnlockAltar", [this](int64_t index) -> int64_t {
        if (index < 0 || static_cast<size_t>(index) >= unlockAltars_.size()) {
            return static_cast<int64_t>(UnlockResult::NotAvailable);
        }
        const UnlockAltar altar = unlockAltars_[static_cast<size_t>(index)];
        return static_cast<int64_t>(UnlockAtAltar(altar));
    });

    // 저주 제단(CurseAltar.loom)
    host.Bind("CurseHpCost", [this]() -> int64_t { return data_.curse.hpCost; });
    host.Bind("CursePayable", [this]() -> bool { return player_.maxHp > data_.curse.hpCost; });
    host.Enum("CurseChoice", {
        {"Relic", CurseChoice::Relic},
        {"Gold", CurseChoice::Gold},
    });
    // 선택지에 바로 넘기는 이름. 내놓은 것이 없거나 유물 슬롯이 가득 차 받을 수 없으면 빈 문자열(숨긴 선택지)이다
    host.Bind("CurseOfferLabel", [this](int64_t choice) -> std::string {
        if (choice == static_cast<int64_t>(CurseChoice::Relic)) {
            const std::string relic = CurseRelicOffer();
            const RelicDef* def = relic.empty() ? nullptr : data_.FindRelic(relic);
            if (!def || RelicCount() >= static_cast<int>(kMaxRelicSlots)) {
                return {};
            }
            return def->name;
        }
        if (choice == static_cast<int64_t>(CurseChoice::Gold)) {
            const int gold = CurseGoldOffer();
            return gold > 0 ? std::to_string(gold) + " gold" : std::string();
        }
        return {};
    });
    host.Enum("CurseResult", {
        {"Accepted", CurseResult::Accepted},
        {"TooWeak", CurseResult::TooWeak},
        {"Unavailable", CurseResult::Unavailable},
        {"CannotCarry", CurseResult::CannotCarry},
    });
    host.Bind("AcceptCurse", [this](int64_t choice) -> int64_t {
        if (choice != static_cast<int64_t>(CurseChoice::Relic) && choice != static_cast<int64_t>(CurseChoice::Gold)) {
            return static_cast<int64_t>(CurseResult::Unavailable);
        }
        return static_cast<int64_t>(AcceptCurse(static_cast<CurseChoice>(choice)));
    });
}

}  // namespace game
