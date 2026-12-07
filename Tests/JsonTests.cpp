// Loom 공용 JSON 테스트. loom::ParseJson 의 문법 검사·이스케이프·숫자(정수 리터럴의 int64)·깊이 제한·오류 위치,
// loom::JsonValue 의 복사·옮기기, loom::JsonReader 의 경로 붙은 오류·필수/선택 멤버·값 읽기를 확인한다

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "Loom/Json.h"
#include "TestSupport.h"

namespace {

using loom::JsonReader;
using loom::JsonValue;
using loom::ParseJson;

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
    if (!Expect(n[0].AsNumber() == -12.0 && n[2].AsNumber() == -0.5 && n[3].AsNumber() == 1000.0 && n[4].AsNumber() == 0.25 &&
                    n[5].AsNumber() == 3e9,
                reason, "숫자 값")) {
        return false;
    }
    int out = 7;
    if (!Expect(n[0].GetInt(out) && out == -12, reason, "정수 GetInt")) {
        return false;
    }
    out = 7;
    // 소수점·지수로 쓴 숫자는 값이 정수여도 정수가 아니다
    return Expect(!n[3].GetInt(out) && !n[6].GetInt(out) && !n[7].GetInt(out) && !n[5].GetInt(out) && out == 7, reason,
                  "1e3·1.5·0.0·3e9 는 GetInt 실패") &&
           Expect(!JsonValue::MakeString("1").GetInt(out), reason, "문자열은 GetInt 실패");
}

// 정수 리터럴은 int64 로 정확히 든다. int64 를 넘는 정수 리터럴은 double 숫자로만 남는다
bool RunJsonIntegerLiteralTest(std::string& reason) {
    JsonValue v;
    std::string error;
    if (!ParseJson("[9223372036854775807, -9223372036854775808, 9223372036854775808, 3000000000, -0, 1.0, 2E0]", v, error)) {
        reason = error;
        return false;
    }
    const auto& n = v.Items();
    int64_t big = 0;
    if (!Expect(n[0].IsInteger() && n[0].GetInt64(big) && big == INT64_MAX, reason, "int64 최댓값") ||
        !Expect(n[1].IsInteger() && n[1].GetInt64(big) && big == INT64_MIN, reason, "int64 최솟값")) {
        return false;
    }
    if (!Expect(n[2].IsNumber() && !n[2].IsInteger() && !n[2].GetInt64(big) && n[2].AsNumber() == 9223372036854775808.0, reason,
                "int64 를 넘는 정수는 double 만")) {
        return false;
    }
    int small = 7;
    if (!Expect(n[3].GetInt64(big) && big == 3000000000LL && !n[3].GetInt(small) && small == 7, reason, "int 를 넘으면 GetInt 실패")) {
        return false;
    }
    if (!Expect(n[4].IsInteger() && n[4].GetInt(small) && small == 0, reason, "-0 은 정수 0")) {
        return false;
    }
    return Expect(!n[5].IsInteger() && !n[6].IsInteger() && n[5].IsNumber() && n[6].AsNumber() == 2.0, reason, "1.0·2E0 은 정수가 아니다") &&
           Expect(JsonValue::MakeInteger(-5).IsInteger() && JsonValue::MakeInteger(-5).AsNumber() == -5.0 && !JsonValue::MakeNumber(5.0).IsInteger(),
                  reason, "Make 함수");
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

// 값은 종류 하나만 담는 공용체라 복사·옮기기·대입을 직접 짰다. 깊은 복사, 종류가 바뀌는 대입, 자기 원소에서 대입, 자기 대입,
// 옮긴 뒤 원본이 null 인지 본다
bool RunJsonValueCopyMoveTest(std::string& reason) {
    // 작은 문자열 최적화를 넘는 긴 문자열이라야 힙 소유권이 실제로 옮겨진다
    const std::string longText = "작은 문자열 최적화 버퍼를 넘도록 충분히 긴 문자열 값";
    JsonValue doc;
    std::string error;
    if (!ParseJson("{\"a\":[1,\"x\",{\"b\":true}],\"s\":\"" + longText + "\",\"n\":-5,\"f\":1.5,\"z\":null}", doc, error)) {
        reason = error;
        return false;
    }
    auto same = [&](const JsonValue& v) {
        int n = 0;
        const JsonValue* a = v.Find("a");
        return v.IsObject() && v.Members().size() == 5 && a != nullptr && a->Items().size() == 3 && a->Items()[0].GetInt(n) &&
               n == 1 && a->Items()[1].AsString() == "x" && a->Items()[2].Find("b") != nullptr && a->Items()[2].Find("b")->AsBool() &&
               v.Find("s")->AsString() == longText && v.Find("n")->GetInt(n) && n == -5 && v.Find("f")->AsNumber() == 1.5 &&
               !v.Find("f")->IsInteger() && v.Find("z")->IsNull();
    };
    JsonValue copy(doc);
    if (!Expect(same(copy) && same(doc), reason, "복사하면 둘 다 온전하다")) {
        return false;
    }
    JsonValue assigned = JsonValue::MakeString(longText);
    assigned = doc;
    if (!Expect(same(assigned) && same(doc), reason, "문자열에 객체를 복사 대입")) {
        return false;
    }
    // 지금 값 안의 원소를 대입해도 원소를 먼저 떠 두므로 온전하다
    assigned = *assigned.Find("a");
    if (!Expect(assigned.IsArray() && assigned.Items().size() == 3 && assigned.Items()[1].AsString() == "x" &&
                    assigned.Items()[2].Find("b")->AsBool(),
                reason, "자기 원소에서 대입")) {
        return false;
    }
    JsonValue& alias = copy;
    copy = alias;
    if (!Expect(same(copy), reason, "자기 대입")) {
        return false;
    }
    JsonValue moved(std::move(copy));
    if (!Expect(same(moved) && copy.IsNull() && copy.Members().empty(), reason, "옮기면 원본은 null")) {
        return false;
    }
    JsonValue target = JsonValue::MakeInteger(7);
    target = std::move(moved);
    if (!Expect(same(target) && moved.IsNull(), reason, "옮겨 대입")) {
        return false;
    }
    JsonValue number = JsonValue::MakeInteger(9);
    number = JsonValue::MakeNumber(2.5);
    int n = 0;
    if (!Expect(number.AsNumber() == 2.5 && !number.IsInteger() && !number.GetInt(n), reason, "정수에 실수 대입")) {
        return false;
    }
    number = JsonValue::MakeInteger(-3);
    return Expect(number.GetInt(n) && n == -3 && number.AsNumber() == -3.0, reason, "실수에 정수 대입");
}

// reader 가 실패했고 오류가 expected 와 같은지
bool ExpectReaderError(const JsonReader& r, bool ok, std::string_view expected, std::string& reason) {
    if (ok) {
        reason = "실패해야 하는데 성공했다: " + std::string(expected);
        return false;
    }
    if (r.Error() != expected) {
        reason = "오류가 다르다: '" + r.Error() + "' (기대: '" + std::string(expected) + "')";
        return false;
    }
    return true;
}

bool RunReaderPathsTest(std::string& reason) {
    JsonReader r;
    if (!Expect(JsonReader::Child("", "a") == "a" && JsonReader::Child("a", "b") == "a.b" && JsonReader::Index("a.b", 2) == "a.b[2]" &&
                    JsonReader::Index("", 0) == "[0]",
                reason, "경로 잇기")) {
        return false;
    }
    return ExpectReaderError(r, r.Fail("", "까닭"), "까닭", reason) && ExpectReaderError(r, r.Fail("x[1]", "까닭"), "x[1]: 까닭", reason);
}

const char* const kReaderDoc = R"JSON({
  "s": "글", "b": true, "i": -3, "big": 5000000000, "f": 1.5, "n": null, "o": { "k": 1 }, "a": [ 1, "x", 2.5 ]
})JSON";

bool RunReaderRequiredTest(std::string& reason) {
    JsonValue doc;
    std::string error;
    if (!ParseJson(kReaderDoc, doc, error)) {
        reason = error;
        return false;
    }
    JsonReader r;
    std::string s;
    bool b = false;
    int i = 0;
    int64_t big = 0;
    double d = 0.0;
    float f = 0.0f;
    if (!Expect(r.ReadString(doc, "s", "p", s) && s == "글" && r.ReadBool(doc, "b", "p", b) && b && r.ReadInt(doc, "i", "p", i) && i == -3 &&
                    r.ReadInt64(doc, "big", "p", big) && big == 5000000000LL && r.ReadNumber(doc, "f", "p", d) && d == 1.5 &&
                    r.ReadFloat(doc, "f", "p", f) && f == 1.5f,
                reason, "맞는 종류 읽기")) {
        return false;
    }
    // 실수 필드는 정수 리터럴도 받는다
    if (!Expect(r.ReadFloat(doc, "i", "p", f) && f == -3.0f && r.ReadNumber(doc, "big", "p", d) && d == 5e9, reason, "정수 리터럴을 실수로")) {
        return false;
    }
    i = 42;
    s = "그대로";
    if (!ExpectReaderError(r, r.ReadInt(doc, "없음", "p", i), "p: 없음 가 없다", reason) ||
        !ExpectReaderError(r, r.ReadInt(doc, "f", "p", i), "p: f 가 정수가 아니다", reason) ||
        !ExpectReaderError(r, r.ReadInt(doc, "big", "p", i), "p: big 가 int 범위를 넘는다", reason) ||
        !ExpectReaderError(r, r.ReadString(doc, "i", "p", s), "p: i 가 문자열이 아니다", reason) ||
        !ExpectReaderError(r, r.ReadBool(doc, "n", "", b), "n 가 불리언이 아니다", reason) ||
        !ExpectReaderError(r, r.ReadFloat(doc, "s", "p", f), "p: s 가 숫자가 아니다", reason)) {
        return false;
    }
    if (!Expect(i == 42 && s == "그대로", reason, "실패해도 out 은 그대로")) {
        return false;
    }
    const JsonValue* o = r.RequireObject(doc, "o", "p");
    const JsonValue* a = r.RequireArray(doc, "a", "p");
    if (!Expect(o != nullptr && o->Find("k") != nullptr && a != nullptr && a->Items().size() == 3, reason, "객체·배열 찾기")) {
        return false;
    }
    return ExpectReaderError(r, r.RequireObject(doc, "a", "p") != nullptr, "p: a 가 객체가 아니다", reason) &&
           ExpectReaderError(r, r.RequireArray(doc, "o", "p") != nullptr, "p: o 가 배열이 아니다", reason) &&
           ExpectReaderError(r, r.Require(doc, "z", "p.q") != nullptr, "p.q: z 가 없다", reason);
}

bool RunReaderOptionalTest(std::string& reason) {
    JsonValue doc;
    std::string error;
    if (!ParseJson(kReaderDoc, doc, error)) {
        reason = error;
        return false;
    }
    JsonReader r;
    int i = 42;
    std::string s = "기본";
    float f = 9.0f;
    const JsonValue* found = &doc;
    if (!Expect(r.OptionalInt(doc, "없음", "p", i) && i == 42 && r.OptionalString(doc, "없음", "p", s) && s == "기본" &&
                    r.OptionalFloat(doc, "없음", "p", f) && f == 9.0f && r.OptionalObject(doc, "없음", "p", found) && found == nullptr,
                reason, "없으면 그대로 성공")) {
        return false;
    }
    if (!Expect(r.OptionalInt(doc, "i", "p", i) && i == -3 && r.OptionalArray(doc, "a", "p", found) && found != nullptr && found->IsArray(),
                reason, "있으면 읽기")) {
        return false;
    }
    // null 은 없는 것이 아니라 종류가 다른 값이다
    return ExpectReaderError(r, r.OptionalInt(doc, "n", "p", i), "p: n 가 정수가 아니다", reason) &&
           ExpectReaderError(r, r.OptionalArray(doc, "o", "p", found), "p: o 가 배열이 아니다", reason) &&
           Expect(found == nullptr && i == -3, reason, "실패한 Optional 은 out 을 바꾸지 않는다(객체는 nullptr)");
}

bool RunReaderValuesTest(std::string& reason) {
    JsonValue doc;
    std::string error;
    if (!ParseJson(kReaderDoc, doc, error)) {
        reason = error;
        return false;
    }
    JsonReader r;
    const auto& items = doc.Find("a")->Items();
    int i = 0;
    std::string s;
    double d = 0.0;
    if (!Expect(r.GetInt(items[0], "a[0]", i) && i == 1 && r.GetString(items[1], "a[1]", s) && s == "x" && r.GetNumber(items[2], "a[2]", d) &&
                    d == 2.5 && r.ExpectObject(*doc.Find("o"), "o") && r.ExpectArray(*doc.Find("a"), "a"),
                reason, "값 읽기")) {
        return false;
    }
    return ExpectReaderError(r, r.GetInt(items[2], "a[2]", i), "a[2]: 정수가 아니다", reason) &&
           ExpectReaderError(r, r.GetInt(*doc.Find("big"), "big", i), "big: int 범위를 넘는다", reason) &&
           ExpectReaderError(r, r.GetString(items[0], "a[0]", s), "a[0]: 문자열이 아니다", reason) &&
           ExpectReaderError(r, r.ExpectObject(items[0], "a[0]"), "a[0]: 객체가 아니다", reason) &&
           ExpectReaderError(r, r.ExpectArray(doc, ""), "배열이 아니다", reason) && Expect(i == 1 && s == "x", reason, "실패해도 out 은 그대로");
}

}  // namespace

void RunJsonTests(int& passed, int& failed) {
    RunTest("Json/scalars_nesting", RunJsonScalarsAndNestingTest, passed, failed);
    RunTest("Json/member_order_duplicate", RunJsonMemberOrderAndDuplicateTest, passed, failed);
    RunTest("Json/string_escapes", RunJsonStringEscapesTest, passed, failed);
    RunTest("Json/bom", RunJsonBomTest, passed, failed);
    RunTest("Json/numbers", RunJsonNumbersTest, passed, failed);
    RunTest("Json/integer_literal", RunJsonIntegerLiteralTest, passed, failed);
    RunTest("Json/error_position", RunJsonErrorPositionTest, passed, failed);
    RunTest("Json/rejects_invalid", RunJsonRejectsInvalidTest, passed, failed);
    RunTest("Json/depth_limit", RunJsonDepthLimitTest, passed, failed);
    RunTest("Json/failure_leaves_out", RunJsonFailureLeavesOutTest, passed, failed);
    RunTest("Json/value_copy_move", RunJsonValueCopyMoveTest, passed, failed);
    RunTest("Json/reader_paths", RunReaderPathsTest, passed, failed);
    RunTest("Json/reader_required", RunReaderRequiredTest, passed, failed);
    RunTest("Json/reader_optional", RunReaderOptionalTest, passed, failed);
    RunTest("Json/reader_values", RunReaderValuesTest, passed, failed);
}
