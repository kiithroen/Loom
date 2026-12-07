// 2계층 데이터 읽기 헤드리스 테스트. framework::ldtk::ParseProject 의 레이어 정의·타일셋 정의·레벨·IntGrid·엔티티·필드·타일 읽기와 지원하지 않는 프로젝트의 오류 위치를 확인한다

#include <string>

#include "Framework/Ldtk.h"
#include "TestSupport.h"

namespace {

bool Expect(bool condition, std::string& reason, const char* what) {
    if (!condition) {
        reason = what;
    }
    return condition;
}

// 읽는 필드만 담은 최소 LDtk 프로젝트. 레이어 정의 둘(IntGrid, Entities), 레벨 둘
const char* const kLdtkMinimal = R"JSON({
  "jsonVersion": "1.5.3",
  "externalLevels": false,
  "worlds": [],
  "defs": { "layers": [
    { "uid": 10, "identifier": "Collision", "__type": "IntGrid", "gridSize": 8,
      "intGridValues": [ { "value": 1, "identifier": "Solid" }, { "value": 2, "identifier": "OneWay" }, { "value": 3, "identifier": null } ] },
    { "uid": 11, "identifier": "Things", "__type": "Entities", "gridSize": 8 }
  ] },
  "levels": [
    { "identifier": "Room_A", "iid": "iid-a", "worldX": 0, "worldY": 16, "pxWid": 32, "pxHei": 16,
      "fieldInstances": [
        { "__identifier": "Title", "__type": "String", "__value": "Start" },
        { "__identifier": "Next", "__type": "String", "__value": null }
      ],
      "layerInstances": [
        { "__identifier": "Things", "__type": "Entities", "layerDefUid": 11, "__gridSize": 8, "__cWid": 4, "__cHei": 2,
          "__pxTotalOffsetX": 0, "__pxTotalOffsetY": 0,
          "entityInstances": [
            { "__identifier": "Door", "iid": "e1", "px": [24, 16], "__pivot": [0.5, 1], "width": 8, "height": 16, "__grid": [3, 1],
              "fieldInstances": [ { "__identifier": "Target", "__type": "Int", "__value": 7 } ] }
          ] },
        { "__identifier": "Collision", "__type": "IntGrid", "layerDefUid": 10, "__gridSize": 8, "__cWid": 4, "__cHei": 2,
          "__pxTotalOffsetX": 0, "__pxTotalOffsetY": 0,
          "intGridCsv": [ 0, 1, 1, 0,  2, 0, 3, 9 ] }
      ] },
    { "identifier": "Room_B", "iid": "iid-b", "worldX": 64, "worldY": -8, "pxWid": 8, "pxHei": 8,
      "fieldInstances": [],
      "layerInstances": [
        { "__identifier": "Collision", "__type": "IntGrid", "layerDefUid": 10, "__gridSize": 8, "__cWid": 1, "__cHei": 1,
          "__pxTotalOffsetX": 0, "__pxTotalOffsetY": 0, "intGridCsv": [ 1 ] }
      ] }
  ]
})JSON";

// 타일셋 정의 하나와 타일이 있는 레이어 셋(Tiles 의 gridTiles, IntGrid·AutoLayer 의 autoLayerTiles)과 타일셋 없는 Entities 레이어
const char* const kLdtkTiles = R"JSON({
  "jsonVersion": "1.5.3",
  "defs": {
    "layers": [
      { "uid": 1, "identifier": "Deco", "__type": "Tiles", "gridSize": 16 },
      { "uid": 2, "identifier": "Collision", "__type": "IntGrid", "gridSize": 16, "intGridValues": [ { "value": 1, "identifier": "Solid" } ] },
      { "uid": 3, "identifier": "Back", "__type": "AutoLayer", "gridSize": 16 },
      { "uid": 4, "identifier": "Things", "__type": "Entities", "gridSize": 16 }
    ],
    "tilesets": [
      { "uid": 7, "identifier": "Tiles", "relPath": "../Assets/tileset.png", "pxWid": 40, "pxHei": 22, "tileGridSize": 16, "spacing": 4, "padding": 2 },
      { "uid": 8, "identifier": "NoImage", "relPath": null, "pxWid": 0, "pxHei": 0, "tileGridSize": 8, "spacing": 0, "padding": 0 }
    ]
  },
  "levels": [
    { "identifier": "L", "iid": "l", "worldX": 0, "worldY": 0, "pxWid": 32, "pxHei": 16, "fieldInstances": [],
      "layerInstances": [
        { "__identifier": "Deco", "__type": "Tiles", "layerDefUid": 1, "__gridSize": 16, "__cWid": 2, "__cHei": 1,
          "__pxTotalOffsetX": 0, "__pxTotalOffsetY": 0, "__tilesetDefUid": 7,
          "gridTiles": [ { "px": [16, 0], "src": [22, 2], "f": 1, "t": 1, "d": [1] }, { "px": [16, 0], "src": [2, 2], "f": 2, "t": 0, "d": [1] } ],
          "autoLayerTiles": [ { "px": [0, 0], "src": [2, 2], "f": 0, "t": 0, "d": [9, 0] } ] },
        { "__identifier": "Collision", "__type": "IntGrid", "layerDefUid": 2, "__gridSize": 16, "__cWid": 2, "__cHei": 1,
          "__pxTotalOffsetX": 0, "__pxTotalOffsetY": 0, "__tilesetDefUid": 7, "intGridCsv": [ 1, 0 ],
          "gridTiles": [], "autoLayerTiles": [ { "px": [0, 0], "src": [22, 2], "f": 3, "t": 1, "d": [5, 0] } ] },
        { "__identifier": "Back", "__type": "AutoLayer", "layerDefUid": 3, "__gridSize": 16, "__cWid": 2, "__cHei": 1,
          "__pxTotalOffsetX": 0, "__pxTotalOffsetY": 0, "__tilesetDefUid": 7,
          "gridTiles": [], "autoLayerTiles": [ { "px": [0, 0], "src": [2, 2], "f": 0, "t": 0, "d": [6, 0] }, { "px": [16, 0], "src": [2, 2], "f": 0, "t": 0, "d": [6, 1] } ] },
        { "__identifier": "Things", "__type": "Entities", "layerDefUid": 4, "__gridSize": 16, "__cWid": 2, "__cHei": 1,
          "__pxTotalOffsetX": 0, "__pxTotalOffsetY": 0, "__tilesetDefUid": null, "gridTiles": [], "autoLayerTiles": [], "entityInstances": [] }
      ] }
  ]
})JSON";

bool RunLdtkParseMinimalTest(std::string& reason) {
    framework::ldtk::Project project;
    std::string error;
    if (!framework::ldtk::ParseProject(kLdtkMinimal, project, error)) {
        reason = error;
        return false;
    }
    using framework::ldtk::LayerType;
    if (!Expect(project.jsonVersion == "1.5.3" && project.layerDefs.size() == 2 && project.levels.size() == 2, reason, "개수")) {
        return false;
    }
    const auto* def = project.FindLayerDef(10);
    if (!Expect(def != nullptr && def->identifier == "Collision" && def->type == LayerType::IntGrid && def->gridSize == 8 &&
                    def->intGridValues.size() == 3 && def->intGridValues[2].identifier.empty(),
                reason, "IntGrid 정의") ||
        !Expect(project.FindLayerDef(11)->type == LayerType::Entities && project.FindLayerDef(99) == nullptr, reason, "정의 찾기")) {
        return false;
    }
    const auto& a = project.levels[0];
    if (!Expect(a.identifier == "Room_A" && a.iid == "iid-a" && a.worldX == 0 && a.worldY == 16 && a.pxWidth == 32 && a.pxHeight == 16 &&
                    a.layers.size() == 2,
                reason, "레벨 A") ||
        !Expect(project.levels[1].identifier == "Room_B" && project.levels[1].worldX == 64 && project.levels[1].worldY == -8, reason, "레벨 B")) {
        return false;
    }
    const auto* title = framework::ldtk::FindField(a.fields, "Title");
    const auto* next = framework::ldtk::FindField(a.fields, "Next");
    if (!Expect(title != nullptr && title->type == "String" && title->value.AsString() == "Start", reason, "문자열 필드") ||
        !Expect(next != nullptr && next->value.IsNull() && framework::ldtk::FindField(a.fields, "None") == nullptr, reason, "null 필드")) {
        return false;
    }
    const auto* grid = a.FindLayer("Collision");
    if (!Expect(grid != nullptr && a.FindLayer("Nope") == nullptr && grid->cellWidth == 4 && grid->cellHeight == 2 && grid->defUid == 10 &&
                    grid->gridSize == 8 && grid->intGrid.size() == 8 && grid->intGrid[1] == 1 && grid->intGrid[4] == 2 && grid->entities.empty(),
                reason, "IntGrid 레이어")) {
        return false;
    }
    if (!Expect(project.IntGridName(*grid, 1) == "Solid" && project.IntGridName(*grid, 2) == "OneWay" && project.IntGridName(*grid, 0).empty() &&
                    project.IntGridName(*grid, 3).empty() && project.IntGridName(*grid, 9).empty(),
                reason, "IntGridName")) {
        return false;
    }
    const auto* things = a.FindLayer("Things");
    if (!Expect(things != nullptr && things->type == LayerType::Entities && things->intGrid.empty() && things->entities.size() == 1, reason,
                "엔티티 레이어")) {
        return false;
    }
    const auto& door = things->entities[0];
    if (!Expect(door.identifier == "Door" && door.iid == "e1" && door.pxX == 24 && door.pxY == 16 && door.pivotX == 0.5f && door.pivotY == 1.0f &&
                    door.width == 8 && door.height == 16 && door.gridX == 3 && door.gridY == 1,
                reason, "엔티티 값")) {
        return false;
    }
    const auto* target = framework::ldtk::FindField(door.fields, "Target");
    int targetValue = 0;
    return Expect(target != nullptr && target->type == "Int" && target->value.GetInt(targetValue) && targetValue == 7, reason, "엔티티 Int 필드");
}

bool SameTile(const framework::ldtk::TileInstance& tile, int pxX, int pxY, int srcX, int srcY, int id, bool flipX, bool flipY) {
    return tile.pxX == pxX && tile.pxY == pxY && tile.srcX == srcX && tile.srcY == srcY && tile.id == id && tile.flipX == flipX &&
           tile.flipY == flipY;
}

// 타일셋 정의와 레이어의 타일: Tiles 레이어는 gridTiles 만, IntGrid·AutoLayer 는 autoLayerTiles 만 파일 순서로 읽고 f 를 뒤집기 둘로 나눈다.
// 타일셋이 없는 레이어와 타일셋 정의가 없는 프로젝트는 -1·빈 목록이다
bool RunLdtkTilesTest(std::string& reason) {
    framework::ldtk::Project project;
    std::string error;
    if (!framework::ldtk::ParseProject(kLdtkTiles, project, error)) {
        reason = error;
        return false;
    }
    const framework::ldtk::TilesetDef* tiles = project.FindTilesetDef(7);
    const framework::ldtk::TilesetDef* noImage = project.FindTilesetDef(8);
    if (!Expect(project.tilesetDefs.size() == 2 && tiles != nullptr && noImage != nullptr && project.FindTilesetDef(9) == nullptr, reason,
                "타일셋 정의 찾기") ||
        !Expect(tiles->identifier == "Tiles" && tiles->relPath == "../Assets/tileset.png" && tiles->pxWidth == 40 && tiles->pxHeight == 22 &&
                    tiles->gridSize == 16 && tiles->spacing == 4 && tiles->padding == 2,
                reason, "타일셋 정의 값") ||
        !Expect(noImage->relPath.empty() && noImage->gridSize == 8, reason, "그림 없는 타일셋")) {
        return false;
    }
    const framework::ldtk::Level& level = project.levels[0];
    const framework::ldtk::Layer* deco = level.FindLayer("Deco");
    const framework::ldtk::Layer* collision = level.FindLayer("Collision");
    const framework::ldtk::Layer* back = level.FindLayer("Back");
    const framework::ldtk::Layer* things = level.FindLayer("Things");
    if (!Expect(deco && collision && back && things, reason, "레이어 찾기") ||
        !Expect(deco->tilesetDefUid == 7 && collision->tilesetDefUid == 7 && back->tilesetDefUid == 7 && things->tilesetDefUid == -1, reason,
                "레이어의 타일셋") ||
        !Expect(deco->tiles.size() == 2 && SameTile(deco->tiles[0], 16, 0, 22, 2, 1, true, false) &&
                    SameTile(deco->tiles[1], 16, 0, 2, 2, 0, false, true),
                reason, "Tiles 레이어는 gridTiles 를 파일 순서로 읽는다") ||
        !Expect(collision->tiles.size() == 1 && SameTile(collision->tiles[0], 0, 0, 22, 2, 1, true, true) && collision->intGrid.size() == 2,
                reason, "IntGrid 레이어는 칸 값과 autoLayerTiles 를 읽는다") ||
        !Expect(back->tiles.size() == 2 && SameTile(back->tiles[0], 0, 0, 2, 2, 0, false, false) && SameTile(back->tiles[1], 16, 0, 2, 2, 0, false, false),
                reason, "AutoLayer 레이어는 autoLayerTiles 를 읽는다") ||
        !Expect(things->tiles.empty(), reason, "타일셋 없는 레이어")) {
        return false;
    }
    framework::ldtk::Project minimal;
    if (!framework::ldtk::ParseProject(kLdtkMinimal, minimal, error)) {
        reason = error;
        return false;
    }
    return Expect(minimal.tilesetDefs.empty() && minimal.levels[0].layers[1].tilesetDefUid == -1 && minimal.levels[0].layers[1].tiles.empty(),
                  reason, "타일셋·타일 키가 없는 프로젝트");
}

// base 의 조각 find 를 repl 로 바꾼 JSON 이 실패하고 오류에 expect 가 들었는지
bool ExpectLdtkErrorIn(const char* base, const std::string& find, const std::string& repl, const char* expect, std::string& reason) {
    std::string json = base;
    const size_t at = json.find(find);
    if (at == std::string::npos) {
        reason = "고칠 조각이 없다: " + find;
        return false;
    }
    json.replace(at, find.size(), repl);
    framework::ldtk::Project project;
    project.jsonVersion = "untouched";
    std::string error;
    if (framework::ldtk::ParseProject(json, project, error)) {
        reason = "실패해야 한다: " + find;
        return false;
    }
    if (error.find(expect) == std::string::npos) {
        reason = std::string("오류에 '") + expect + "' 가 없다: " + error;
        return false;
    }
    if (project.jsonVersion != "untouched") {
        reason = "실패했는데 out 이 바뀌었다";
        return false;
    }
    return true;
}

bool ExpectLdtkError(const std::string& find, const std::string& repl, const char* expect, std::string& reason) {
    return ExpectLdtkErrorIn(kLdtkMinimal, find, repl, expect, reason);
}

bool RunLdtkErrorsTest(std::string& reason) {
    return ExpectLdtkError("\"externalLevels\": false", "\"externalLevels\": true", "externalLevels", reason) &&
           ExpectLdtkError("\"worlds\": []", "\"worlds\": [ {} ]", "worlds", reason) &&
           ExpectLdtkError("[ 0, 1, 1, 0,  2, 0, 3, 9 ]", "[ 0, 1, 1 ]", "levels[0].layerInstances[1]", reason) &&
           ExpectLdtkError("\"__identifier\": \"Collision\", \"__type\": \"IntGrid\", \"layerDefUid\": 10, \"__gridSize\": 8, \"__cWid\": 1",
                           "\"__type\": \"IntGrid\", \"layerDefUid\": 10, \"__gridSize\": 8, \"__cWid\": 1", "levels[1].layerInstances[0]", reason) &&
           ExpectLdtkError("\"__cHei\": 2,\n          \"__pxTotalOffsetX\": 0", "\"__cHei\": 2,\n          \"__pxTotalOffsetX\": 4", "levels[0].layerInstances[0]",
                           reason) &&
           ExpectLdtkError("\"identifier\": \"Things\", \"__type\": \"Entities\"", "\"identifier\": \"Things\", \"__type\": \"Foo\"", "defs.layers[1]", reason) &&
           ExpectLdtkError("\"layerInstances\": [\n        { \"__identifier\": \"Collision\", \"__type\": \"IntGrid\", \"layerDefUid\": 10, \"__gridSize\": 8, \"__cWid\": 1",
                           "\"layerInstances\": null, \"x\": [\n        { \"__identifier\": \"Collision\", \"__type\": \"IntGrid\", \"layerDefUid\": 10, \"__gridSize\": 8, \"__cWid\": 1",
                           "levels[1]", reason) &&
           ExpectLdtkError("\"px\": [24, 16]", "\"px\": [24]", "levels[0].layerInstances[0].entityInstances[0]: px 가 [x, y] 정수 배열이 아니다", reason);
}

bool RunLdtkTileErrorsTest(std::string& reason) {
    return ExpectLdtkErrorIn(kLdtkTiles, "\"__tilesetDefUid\": 7, \"intGridCsv\"", "\"__tilesetDefUid\": null, \"intGridCsv\"",
                             "levels[0].layerInstances[1]: 타일셋(__tilesetDefUid) 없이 타일이 있다", reason) &&
           ExpectLdtkErrorIn(kLdtkTiles, "\"__tilesetDefUid\": 7, \"intGridCsv\"", "\"__tilesetDefUid\": 9, \"intGridCsv\"",
                             "levels[0].layerInstances[1]: 타일셋 9 이 defs.tilesets 에 없다", reason) &&
           ExpectLdtkErrorIn(kLdtkTiles, "\"f\": 3", "\"f\": 4", "levels[0].layerInstances[1].autoLayerTiles[0]: f", reason) &&
           ExpectLdtkErrorIn(kLdtkTiles, "\"src\": [22, 2], \"f\": 1", "\"src\": [22], \"f\": 1",
                             "levels[0].layerInstances[0].gridTiles[0]: src", reason) &&
           ExpectLdtkErrorIn(kLdtkTiles, "\"tileGridSize\": 8", "\"tileGridSize\": \"8\"", "defs.tilesets[1]", reason) &&
           ExpectLdtkErrorIn(kLdtkTiles, "\"tilesets\": [", "\"tilesets\": 3, \"x\": [", "tilesets 가 배열이 아니다", reason);
}

bool RunLdtkJsonErrorTest(std::string& reason) {
    framework::ldtk::Project project;
    std::string error;
    if (!Expect(!framework::ldtk::ParseProject("{\"a\":", project, error), reason, "JSON 오류는 실패")) {
        return false;
    }
    return Expect(error.compare(0, 2, "1:") == 0, reason, "JSON 오류 위치");
}

}  // namespace

void RunFrameworkDataTests(int& passed, int& failed) {
    RunTest("FrameworkData/ldtk_parse_minimal", RunLdtkParseMinimalTest, passed, failed);
    RunTest("FrameworkData/ldtk_errors", RunLdtkErrorsTest, passed, failed);
    RunTest("FrameworkData/ldtk_tiles", RunLdtkTilesTest, passed, failed);
    RunTest("FrameworkData/ldtk_tile_errors", RunLdtkTileErrorsTest, passed, failed);
    RunTest("FrameworkData/ldtk_json_error", RunLdtkJsonErrorTest, passed, failed);
}
