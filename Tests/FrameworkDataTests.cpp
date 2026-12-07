// 2계층 데이터 읽기 헤드리스 테스트. framework::ldtk::ParseProject 의 레이어 정의·레벨·IntGrid·엔티티·필드 읽기와 지원하지 않는 프로젝트의 오류 위치를 확인한다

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

// kLdtkMinimal 의 조각 find 를 repl 로 바꾼 JSON 이 실패하고 오류에 expect 가 들었는지
bool ExpectLdtkError(const std::string& find, const std::string& repl, const char* expect, std::string& reason) {
    std::string json = kLdtkMinimal;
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
    RunTest("FrameworkData/ldtk_json_error", RunLdtkJsonErrorTest, passed, failed);
}
