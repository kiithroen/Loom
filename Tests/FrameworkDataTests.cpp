// 2계층 데이터 읽기 헤드리스 테스트. framework::ParseJson 의 문법 검사·이스케이프·숫자·깊이 제한·오류 위치와
// framework::ldtk::ParseProject 의 레이어 정의·레벨·IntGrid·엔티티·필드 읽기와 지원하지 않는 프로젝트의 오류 위치를 확인한다

#include <cmath>
#include <string>
#include <string_view>

#include "Framework/Json.h"
#include "Framework/Ldtk.h"
#include "TestSupport.h"

namespace {

using framework::JsonValue;
using framework::ParseJson;

bool Expect(bool condition, std::string& reason, const char* what) {
    if (!condition) {
        reason = what;
    }
    return condition;
}

// text 가 실패하고 오류가 prefix 로 시작하는지
bool ExpectJsonError(std::string_view text, std::string_view prefix, std::string& reason) {
    JsonValue value;
    std::string error;
    if (ParseJson(text, value, error)) {
        reason = "실패해야 하는데 성공했다: " + std::string(text.substr(0, 40));
        return false;
    }
    if (!prefix.empty() && error.compare(0, prefix.size(), prefix) != 0) {
        reason = "오류 위치가 다르다: " + error;
        return false;
    }
    return true;
}

bool RunJsonScalarsAndNestingTest(std::string& reason) {
    JsonValue v;
    std::string error;
    if (!ParseJson(" \t\r\n{\"a\":[1,true,null,\"x\"],\"b\":{\"c\":false},\"d\":[]}\n", v, error)) {
        reason = error;
        return false;
    }
    if (!Expect(v.IsObject() && v.Members().size() == 3, reason, "루트 객체")) {
        return false;
    }
    const JsonValue* a = v.Find("a");
    if (!Expect(a != nullptr && a->IsArray() && a->Items().size() == 4, reason, "배열 a")) {
        return false;
    }
    if (!Expect(a->Items()[0].IsNumber() && a->Items()[1].AsBool() && a->Items()[2].IsNull() && a->Items()[3].AsString() == "x", reason,
                "배열 원소")) {
        return false;
    }
    const JsonValue* c = v.Find("b") != nullptr ? v.Find("b")->Find("c") : nullptr;
    if (!Expect(c != nullptr && c->IsBool() && !c->AsBool(), reason, "중첩 객체")) {
        return false;
    }
    if (!Expect(v.Find("d")->IsArray() && v.Find("d")->Items().empty(), reason, "빈 배열")) {
        return false;
    }
    // 종류가 다르면 기본값을 준다
    return Expect(v.Find("a")->AsString().empty() && v.AsNumber() == 0.0 && v.Items().empty() && a->Members().empty() &&
                      a->Find("x") == nullptr,
                  reason, "종류가 다를 때 기본값");
}

bool RunJsonMemberOrderAndDuplicateTest(std::string& reason) {
    JsonValue v;
    std::string error;
    if (!ParseJson("{\"z\":1,\"a\":2,\"z\":3}", v, error)) {
        reason = error;
        return false;
    }
    const auto& members = v.Members();
    if (!Expect(members.size() == 3 && members[0].first == "z" && members[1].first == "a" && members[2].first == "z", reason, "읽은 순서")) {
        return false;
    }
    return Expect(v.Find("z")->AsNumber() == 1.0, reason, "중복 키는 처음 것");
}

bool RunJsonStringEscapesTest(std::string& reason) {
    JsonValue v;
    std::string error;
    if (!ParseJson("\"a\\\"\\\\\\/\\b\\f\\n\\r\\t\\u00e9\\ud83d\\ude00z\"", v, error)) {
        reason = error;
        return false;
    }
    const std::string expected = std::string("a\"\\/\b\f\n\r\t") + "\xC3\xA9" + "\xF0\x9F\x98\x80" + "z";
    if (!Expect(v.AsString() == expected, reason, "이스케이프 풀이")) {
        return false;
    }
    JsonValue raw;
    if (!ParseJson("\"\xEC\x95\x88\xEB\x85\x95\"", raw, error)) {
        reason = error;
        return false;
    }
    return Expect(raw.AsString() == "\xEC\x95\x88\xEB\x85\x95", reason, "UTF-8 통과");
}

bool RunJsonBomTest(std::string& reason) {
    JsonValue v;
    std::string error;
    if (!ParseJson("\xEF\xBB\xBF  [1]", v, error)) {
        reason = error;
        return false;
    }
    return Expect(v.IsArray() && v.Items().size() == 1, reason, "BOM 뒤 배열");
}

bool RunJsonNumbersTest(std::string& reason) {
    JsonValue v;
    std::string error;
    if (!ParseJson("[-12, 0, -0.5, 1e3, 2.5E-1, 3e9, 1.5, 0.0]", v, error)) {
        reason = error;
        return false;
    }
    const auto& n = v.Items();
    if (!Expect(n[0].AsNumber() == -12.0 && n[2].AsNumber() == -0.5 && n[3].AsNumber() == 1000.0 && n[4].AsNumber() == 0.25, reason,
                "숫자 값")) {
        return false;
    }
    int out = 7;
    if (!Expect(n[0].GetInt(out) && out == -12, reason, "정수 GetInt") || !Expect(n[3].GetInt(out) && out == 1000, reason, "지수 정수")) {
        return false;
    }
    out = 7;
    if (!Expect(!n[6].GetInt(out) && !n[5].GetInt(out) && out == 7, reason, "1.5 와 3e9 는 GetInt 실패")) {
        return false;
    }
    return Expect(!JsonValue::MakeString("1").GetInt(out), reason, "문자열은 GetInt 실패");
}

bool RunJsonErrorPositionTest(std::string& reason) {
    if (!ExpectJsonError("{\n\"a\": [1, 2,]\n}", "2:12: 알 수 없는 값이다", reason)) {
        return false;
    }
    if (!ExpectJsonError("\n\n  \"abc", "3:3: 문자열이 닫히지 않았다", reason)) {
        return false;
    }
    return ExpectJsonError("[1] x", "1:5:", reason);
}

bool RunJsonRejectsInvalidTest(std::string& reason) {
    static const char* const bad[] = {
        "",           "01",          "+1",         ".5",       "1.",        "0x10",     "NaN",         "Infinity",   "-",
        "1e",         "[1,]",        "{\"a\":1,}", "{'a':1}",  "'a'",       "[1 2]",    "{\"a\" 1}",   "{a:1}",      "[",
        "{",          "tru",         "nul",        "// c\n1",  "/* c */ 1", "1e999",    "\"a\\x\"",    "\"\\u12\"",  "\"\\u12g4\"",
        "[1] [2]",    "{\"a\":1}}",  "\"\t\"",     "\"\n\"",   "\"\\ud800\"", "\"\\udc00\"", "\"\\ud800\\u0041\"",
    };
    for (const char* text : bad) {
        if (!ExpectJsonError(text, "", reason)) {
            reason += std::string(" [") + text + "]";
            return false;
        }
    }
    return true;
}

bool RunJsonDepthLimitTest(std::string& reason) {
    JsonValue v;
    std::string error;
    const std::string deep(300, '[');
    if (!ExpectJsonError(deep + std::string(300, ']'), "1:", reason)) {
        return false;
    }
    const std::string ok = std::string(256, '[') + std::string(256, ']');
    if (!ParseJson(ok, v, error)) {
        reason = "깊이 256 은 허용해야 한다: " + error;
        return false;
    }
    return true;
}

bool RunJsonFailureLeavesOutTest(std::string& reason) {
    JsonValue v = JsonValue::MakeNumber(5.0);
    std::string error;
    if (!Expect(!ParseJson("[1,", v, error), reason, "실패해야 한다")) {
        return false;
    }
    return Expect(v.IsNumber() && v.AsNumber() == 5.0, reason, "실패해도 out 은 그대로");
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
            { "__identifier": "Door", "iid": "e1", "px": [24, 16], "__pivot": [0.5, 1], "width": 8, "height": 16, "__grid": [3, 2],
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
                    door.width == 8 && door.height == 16 && door.gridX == 3 && door.gridY == 2,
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
    RunTest("FrameworkData/json_scalars_nesting", RunJsonScalarsAndNestingTest, passed, failed);
    RunTest("FrameworkData/json_member_order_duplicate", RunJsonMemberOrderAndDuplicateTest, passed, failed);
    RunTest("FrameworkData/json_string_escapes", RunJsonStringEscapesTest, passed, failed);
    RunTest("FrameworkData/json_bom", RunJsonBomTest, passed, failed);
    RunTest("FrameworkData/json_numbers", RunJsonNumbersTest, passed, failed);
    RunTest("FrameworkData/json_error_position", RunJsonErrorPositionTest, passed, failed);
    RunTest("FrameworkData/json_rejects_invalid", RunJsonRejectsInvalidTest, passed, failed);
    RunTest("FrameworkData/json_depth_limit", RunJsonDepthLimitTest, passed, failed);
    RunTest("FrameworkData/json_failure_leaves_out", RunJsonFailureLeavesOutTest, passed, failed);
    RunTest("FrameworkData/ldtk_parse_minimal", RunLdtkParseMinimalTest, passed, failed);
    RunTest("FrameworkData/ldtk_errors", RunLdtkErrorsTest, passed, failed);
    RunTest("FrameworkData/ldtk_json_error", RunLdtkJsonErrorTest, passed, failed);
}
