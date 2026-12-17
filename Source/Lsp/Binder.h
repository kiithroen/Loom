#pragma once

// 분석 계층 안에서만 쓰는 이름 묶기. Project::Build 가 선언 모으기(Declare*) → 타입 이름 풀기(ResolveTypes) → 덮어쓰기 잇기
// (LinkOverrides) → 파일마다 묶기(BindFile) 순서로 부르고, 기능(완성·인자 도움말)은 EnterAt 으로 그 자리의 문맥을 되살린 뒤
// 기록 없이 식 타입만 계산한다

#include <map>
#include <string_view>
#include <vector>

#include "Lsp/Analysis.h"

namespace loom::lsp {

class Binder {
public:
    explicit Binder(Project& project) : p_(project) {}

    void DeclareHost();
    void DeclareFile(int file);
    void ResolveTypes();
    // 컴파일러가 덮어쓰는 선언끼리 잇는다: 맨 바깥 override 를 뿌리에(overrideTarget_·overrides_), 스크립트 멤버를 같은 자리의
    // 앞 층 멤버에(slotBase_). 타입을 비교하므로 ResolveTypes 뒤, ScriptChain 이 패치를 보므로 BindFile 앞에 부른다
    void LinkOverrides();
    void BindFile(int file);

    // file 의 pos 자리 문맥(스크립트·상태·함수, 그 자리 앞에서 선언된 지역)을 세운다. 이후 묶기는 기록하지 않는다
    void EnterAt(int file, Position pos);
    // 식 원문 하나를 읽어 지금 문맥에서 타입을 계산한다(점 앞 받는 쪽). 읽지 못하면 Unknown
    TypeRef TypeOfSource(std::string_view source);

    int Script() const { return script_; }
    int State() const { return state_; }
    int Body() const { return body_; }
    // 안쪽 범위부터 보이는 지역 이름(인자 포함)
    std::vector<int> VisibleLocals() const;
    ScopeKind InnermostKind() const { return innermost_; }

    int LookupLocal(std::string_view name) const;
    int LookupScriptMember(std::string_view name) const;
    int LookupState(std::string_view name) const;
    int LookupTopLevel(std::string_view name, std::string_view qualifier = {}) const;
    int LookupNamespace(std::string_view name) const;
    int LookupName(std::string_view name) const;
    // 점 앞에 온 이름. 값 이름(지역·필드·상수·enum)이 아니면 같은 이름의 네임스페이스가 이긴다
    int LookupReceiver(std::string_view name) const;
    int LookupCallee(std::string_view name) const;
    int LookupType(std::string_view name, std::string_view qualifier = {}) const;
    int LookupScript(std::string_view name, std::string_view qualifier = {}) const;
    int LookupMember(const TypeRef& receiver, std::string_view name) const;
    // 스크립트와 조상(가까운 것부터). 스크립트마다 그 override script 패치가 바로 뒤(높은 레이어부터)에 온다.
    // 순환을 막으려고 깊이를 자른다
    std::vector<int> ScriptChain() const;

private:
    Project& p_;
    int file_ = -1;
    SourceFile* f_ = nullptr;
    int script_ = -1;
    int state_ = -1;
    int body_ = -1;
    bool record_ = true;
    ScopeKind innermost_ = ScopeKind::File;
    std::vector<int> scopeStack_;              // f_->scopes 번호
    std::vector<std::vector<int>> localStack_; // 범위마다 지금까지 보이는 지역
    std::map<const Stmt*, int> declOf_;        // 선언 문장 → 심볼(Declare 가 채우고 Bind 가 읽는다)
    std::map<int, const Stmt*> scriptStmtOf_;  // script 심볼 → 선언 AST(ResolveTypes 에서 조상 상속을 풀 때 쓴다)
    std::vector<int> overrideDecls_;           // 맨 바깥 override 선언(선언 모으기 순서 = 레이어 오름차순). LinkOverrides 가 잇는다

    void LinkTopLevelOverrides();
    // body 는 script 심볼 → 덮어쓸 수 있는 멤버(선언 순서)
    void LinkScriptMembers(int script, const std::map<int, std::vector<int>>& body);

    int NewSymbol(SymbolKind kind, const Token& name, int parent);
    void RegisterTopLevel(int id, const Stmt& stmt);
    void Occ(const Token& token, int symbol, bool declaration = false);
    int EventSymbol(const Token& name);
    // 적은 타입. array 면 그 타입을 요소로 하는 표 참조(int[])다
    TypeRef TypeFromToken(const Token& token, bool array = false, const Token& qualifier = {}) const;
    TypeRef TypeOcc(const Token& token, bool array = false, const Token& qualifier = {});
    void FixType(TypeRef& type) const;
    int DeclareLocal(SymbolKind kind, const Token& name, TypeRef type, const Stmt* decl);
    int DeclareFunction(const Stmt& stmt, SymbolKind kind, int parent);
    int DeclareHandler(const Stmt& stmt, int parent);
    void DeclareScript(const Stmt& stmt);
    void DeclareEnum(const Stmt& stmt);
    void DeclareRecord(const Stmt& stmt);
    void PushScope(ScopeKind kind, Range range, int owner);
    void PopScope();

    void BindTop(const Stmt& stmt);
    void BindScript(const Stmt& stmt);
    void BindFunction(const Stmt& stmt);
    void BindHandler(const Stmt& stmt);
    void BindStmt(const Stmt& stmt);
    TypeRef BindExpr(const Expr& expr, const TypeRef* expected = nullptr);
    TypeRef BindCall(const Expr& expr);
    TypeRef BindReceiver(const Expr& left);
    TypeRef BindRecordInit(const Expr& expr, const TypeRef* expected);
    TypeRef ValueType(int symbol) const;

    // 토큰 자리 계산
    int TokenIndex(const Token& token) const;
    Range BraceRange(const Token& from) const;     // from 뒤 첫 '{' 부터 짝 '}' 까지
    Range ExtentFrom(const Token& from) const;     // from 부터 ';' 또는 '{…}' 까지
    Range ForRange(const Token& forToken) const;   // for 부터 몸통 끝까지
    std::string InitializerText(const Token& name) const;  // 이름 뒤 '=' 부터 ';' 앞까지의 원문
    std::string LeadingDoc(Position pos) const;
};

// 공용 도우미(Features 도 쓴다)
int CodepointLength(std::string_view text);
Position TokenStart(const Token& token);
Position TokenEnd(const Token& token);
std::string_view LineText(const SourceFile& file, int line);
TypeRef FromHostType(HostType type);
TypeRef TypeFromKeyword(TokenKind kind);

}  // namespace loom::lsp
