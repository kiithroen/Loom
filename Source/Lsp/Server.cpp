#include "Lsp/Server.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "Loom/Builtins.h"
#include "Loom/Debug.h"
#include "Loom/Json.h"
#include "Loom/FolderList.h"
#include "Loom/Lexer.h"
#include "Loom/StdLib.h"
#include "Lsp/Analysis.h"
#include "Lsp/Binder.h"
#include "Lsp/LspJson.h"

namespace loom::lsp {

namespace fs = std::filesystem;

namespace {

constexpr int kErrorInvalidParams = -32602;
constexpr int kErrorMethodNotFound = -32601;
constexpr int kErrorRequestFailed = -32803;

const char* const kSemanticTypes[kSemTypeCount] = {"class",      "enum",   "struct", "parameter", "variable", "property",
                                                    "enumMember", "event",  "function", "method",  "type"};
const char* const kSemanticModifiers[] = {"declaration", "readonly", "defaultLibrary", "async"};

// ---- 경로와 URI --------------------------------------------------------------------------------------------------

std::string Lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

// 경로를 비교·표시용 꼴로 맞춘다: 슬래시는 '/', 드라이브 문자는 소문자
std::string NormalizePath(std::string path) {
    std::replace(path.begin(), path.end(), '\\', '/');
    if (path.size() >= 2 && path[1] == ':') {
        path[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(path[0])));
    }
    return path;
}

// 대소문자를 가리지 않는 비교 열쇠(Windows 파일 시스템)
std::string PathKey(std::string_view path) { return Lower(NormalizePath(std::string(path))); }

// path 가 dir 이거나 그 아래인지 본다(대소문자를 가리지 않는다)
bool UnderDir(std::string_view path, std::string_view dir) {
    const std::string pathKey = PathKey(path);
    const std::string dirKey = PathKey(dir);
    return pathKey == dirKey || pathKey.starts_with(dirKey + "/");
}

fs::path ToFsPath(std::string_view utf8) {
    std::u8string u8(utf8.begin(), utf8.end());
    return fs::path(u8);
}

std::string FromFsPath(const fs::path& path) {
    std::u8string u8 = path.generic_u8string();
    return NormalizePath(std::string(u8.begin(), u8.end()));
}

std::string ParentDir(std::string_view path) {
    size_t slash = path.find_last_of('/');
    return slash == std::string_view::npos ? std::string() : std::string(path.substr(0, slash));
}

std::string FileName(std::string_view path) {
    size_t slash = path.find_last_of('/');
    return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
}

int HexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string UriToPath(std::string_view uri) {
    if (uri.starts_with("file://")) {
        uri.remove_prefix(7);
    }
    std::string decoded;
    for (size_t i = 0; i < uri.size(); i++) {
        if (uri[i] == '%' && i + 2 < uri.size() && HexValue(uri[i + 1]) >= 0 && HexValue(uri[i + 2]) >= 0) {
            decoded += static_cast<char>(HexValue(uri[i + 1]) * 16 + HexValue(uri[i + 2]));
            i += 2;
        } else {
            decoded += uri[i];
        }
    }
    // "/d:/x" 꼴의 Windows 경로는 앞 '/' 를 뗀다
    if (decoded.size() >= 3 && decoded[0] == '/' && decoded[2] == ':') {
        decoded.erase(0, 1);
    }
    return NormalizePath(decoded);
}

// VS Code 가 쓰는 꼴(file:///d%3A/...)로 만든다. 예약 문자와 UTF-8 바이트는 퍼센트 인코딩한다
std::string PathToUri(std::string_view path) {
    std::string out = "file://";
    if (!path.starts_with("/")) {
        out += '/';
    }
    static const char* hex = "0123456789ABCDEF";
    for (unsigned char c : path) {
        if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~' || c == '/') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

bool ReadFileText(const std::string& path, std::string& out) {
    std::ifstream file(ToFsPath(path), std::ios::binary);
    if (!file) {
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    out = buffer.str();
    return true;
}

// ---- 줄·칸 변환(LSP 는 0 부터 세는 UTF-16 칸) -----------------------------------------------------------------------

int Utf8SequenceLength(unsigned char c) {
    if (c < 0x80) return 1;
    if ((c >> 5) == 0x6) return 2;
    if ((c >> 4) == 0xE) return 3;
    if ((c >> 3) == 0x1E) return 4;
    return 1;
}

Position FromLsp(const SourceFile& f, int line, int character) {
    if (line < 0) line = 0;
    if (character < 0) character = 0;
    std::string_view text = LineText(f, line + 1);
    int units = 0;
    int column = 1;
    for (size_t i = 0; i < text.size() && units < character;) {
        int len = Utf8SequenceLength(static_cast<unsigned char>(text[i]));
        units += len == 4 ? 2 : 1;
        i += static_cast<size_t>(len);
        column++;
    }
    return {line + 1, column};
}

int Utf16Column(const SourceFile& f, Position pos) {
    int targetCol = std::max(pos.column, 1);
    std::string_view text = LineText(f, pos.line);
    int units = 0;
    int column = 1;
    for (size_t i = 0; i < text.size() && column < targetCol;) {
        int len = Utf8SequenceLength(static_cast<unsigned char>(text[i]));
        units += len == 4 ? 2 : 1;
        i += static_cast<size_t>(len);
        column++;
    }
    return units + (targetCol - column);  // 줄 끝을 넘는 칸은 그대로 더한다
}

std::string JPos(const SourceFile& f, Position p) {
    return JObj({{"line", JNum(p.line - 1)}, {"character", JNum(Utf16Column(f, p))}});
}

std::string JRange(const SourceFile& f, Range r) {
    return JObj({{"start", JPos(f, r.start)}, {"end", JPos(f, r.end)}});
}

Range NameRange(Position pos, int length) { return {pos, {pos.line, pos.column + length}}; }

// ---- JSON 읽기 도우미 ----------------------------------------------------------------------------------------------

const JsonValue* Get(const JsonValue* v, std::string_view key) { return v ? v->Find(key) : nullptr; }

std::string GetString(const JsonValue* v, std::string_view key) {
    const JsonValue* s = Get(v, key);
    return s && s->IsString() ? s->AsString() : std::string();
}

int GetInt(const JsonValue* v, std::string_view key, int fallback = 0) {
    const JsonValue* n = Get(v, key);
    return n && n->IsNumber() ? static_cast<int>(n->AsNumber()) : fallback;
}

// 원래 요청의 id 를 그대로 되돌린다(정수나 문자열)
std::string IdText(const JsonValue* id) {
    if (!id) {
        return JNull();
    }
    if (id->IsString()) {
        return JStr(id->AsString());
    }
    if (id->IsNumber()) {
        int64_t n = 0;
        return id->GetInt64(n) ? JNum(n) : JNum(static_cast<int64_t>(id->AsNumber()));
    }
    return JNull();
}

int LspSymbolKind(SymbolKind kind) {
    switch (kind) {
        case SymbolKind::Script: return 5;        // Class
        case SymbolKind::State: return 10;        // Enum(상태 하나하나는 고를 수 있는 값)
        case SymbolKind::Signal: return 24;       // Event
        case SymbolKind::Event: return 24;
        case SymbolKind::Field: return 8;         // Field
        case SymbolKind::Function: return 12;     // Function
        case SymbolKind::Method: return 6;        // Method
        case SymbolKind::Handler: return 24;
        case SymbolKind::Param:
        case SymbolKind::Local: return 13;        // Variable
        case SymbolKind::Const:
        case SymbolKind::ConstArray: return 14;   // Constant
        case SymbolKind::Enum:
        case SymbolKind::HostEnum: return 10;
        case SymbolKind::EnumMember:
        case SymbolKind::HostEnumMember: return 22;
        case SymbolKind::Record: return 23;       // Struct
        case SymbolKind::RecordField: return 8;
        case SymbolKind::HostFunction: return 12;
        case SymbolKind::HostProperty: return 7;  // Property
        case SymbolKind::Builtin: return 14;
        case SymbolKind::ValueMember: return 8;
    }
    return 13;
}

int LspCompletionKind(CompletionKind kind) {
    switch (kind) {
        case CompletionKind::Method: return 2;
        case CompletionKind::Function: return 3;
        case CompletionKind::Field: return 5;
        case CompletionKind::Variable: return 6;
        case CompletionKind::Class: return 7;
        case CompletionKind::Property: return 10;
        case CompletionKind::Enum: return 13;
        case CompletionKind::Keyword: return 14;
        case CompletionKind::Snippet: return 15;
        case CompletionKind::Constant: return 21;
        case CompletionKind::Struct: return 22;
        case CompletionKind::Event: return 23;
        case CompletionKind::EnumMember: return 20;
    }
    return 1;
}

// 이름 바꾸기의 새 이름으로 쓸 수 있는가. 키워드는 렉서의 키워드 표로, 언어 내장 이름(TickRate·Seconds)은 Builtins.h 로 거른다
bool IsIdentifier(std::string_view name) {
    if (name.empty() || std::isdigit(static_cast<unsigned char>(name[0]))) {
        return false;
    }
    for (char c : name) {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') {
            return false;
        }
    }
    return !IsKeyword(name) && !IsBuiltinName(name);
}

// ---- 호스트 등록 자리 찾기 ------------------------------------------------------------------------------------------

struct HostSite {
    std::string path;
    int line = 0;    // 1 부터
    int column = 0;  // 1 부터, 코드 포인트
    std::string doc;
};

// C++ 소스에서 "이름" 또는 "이름(" 문자열 리터럴로 등록한 자리를 찾아 이름 → 자리 표를 만든다(처음 것이 이긴다).
// 이름 앞에 반환 enum 타입을 적은 등록("타입 이름", "타입 이름(")은 둘째 낱말이 이름이다. 바로 위의 // 주석 줄을 설명으로 붙인다
std::map<std::string, HostSite, std::less<>> ScanHostSites(const std::vector<std::string>& files,
                                                            const std::set<std::string, std::less<>>& names) {
    std::map<std::string, HostSite, std::less<>> sites;
    for (const std::string& path : files) {
        std::string text;
        if (!ReadFileText(path, text)) {
            continue;
        }
        std::vector<std::string_view> lines;
        size_t start = 0;
        for (size_t i = 0; i <= text.size(); i++) {
            if (i == text.size() || text[i] == '\n') {
                std::string_view line = std::string_view(text).substr(start, i - start);
                if (!line.empty() && line.back() == '\r') {
                    line.remove_suffix(1);
                }
                lines.push_back(line);
                start = i + 1;
            }
        }
        for (size_t l = 0; l < lines.size(); l++) {
            std::string_view line = lines[l];
            auto wordEnd = [&](size_t from) {
                while (from < line.size() && (std::isalnum(static_cast<unsigned char>(line[from])) || line[from] == '_')) {
                    from++;
                }
                return from;
            };
            for (size_t q = line.find('"'); q != std::string_view::npos; q = line.find('"', q + 1)) {
                size_t nameStart = q + 1;
                size_t end = wordEnd(nameStart);
                if (end > nameStart && end < line.size() && (line[end] == ' ' || line[end] == '\t')) {
                    const size_t next = line.find_first_not_of(" \t", end);
                    if (next != std::string_view::npos && wordEnd(next) > next) {
                        nameStart = next;
                        end = wordEnd(next);
                    }
                }
                if (end == nameStart || end >= line.size() || (line[end] != '"' && line[end] != '(')) {
                    continue;
                }
                std::string name(line.substr(nameStart, end - nameStart));
                if (!names.contains(name) || sites.contains(name)) {
                    continue;
                }
                HostSite site;
                site.path = path;
                site.line = static_cast<int>(l) + 1;
                site.column = 1 + CodepointLength(line.substr(0, nameStart));
                std::vector<std::string> doc;
                for (size_t up = l; up-- > 0;) {
                    std::string_view above = lines[up];
                    size_t first = above.find_first_not_of(" \t");
                    if (first == std::string_view::npos || above.substr(first, 2) != "//") {
                        break;
                    }
                    std::string_view body = above.substr(first);
                    size_t textStart = body.find_first_not_of('/');
                    body = textStart == std::string_view::npos ? std::string_view() : body.substr(textStart);
                    size_t trim = body.find_first_not_of(' ');
                    doc.emplace_back(trim == std::string_view::npos ? std::string_view() : body.substr(trim));
                }
                for (auto it = doc.rbegin(); it != doc.rend(); ++it) {
                    if (!site.doc.empty()) {
                        site.doc += '\n';
                    }
                    site.doc += *it;
                }
                sites.emplace(std::move(name), std::move(site));
            }
        }
    }
    return sites;
}

bool ShouldSkipDir(std::string_view name) {
    return name.starts_with(".") || name.starts_with("build") || name == "node_modules" || name == "dist" ||
           name == "Binaries" || name == "Intermediate" || name == "Saved" || name == "DerivedDataCache" ||
           name == "External";
}

// dir 아래 depth 단계까지의 .cpp·.h 를 이름 순서로 모은다. 산출물 폴더(ShouldSkipDir)는 들어가지 않는다
void CollectSources(const fs::path& dir, int depth, std::vector<std::string>& out) {
    std::error_code ec;
    std::vector<fs::path> entries;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        entries.push_back(entry.path());
    }
    std::sort(entries.begin(), entries.end());
    for (const fs::path& p : entries) {
        std::error_code e2;
        if (fs::is_directory(p, e2)) {
            if (depth > 0 && !ShouldSkipDir(FromFsPath(p.filename()))) {
                CollectSources(p, depth - 1, out);
            }
        } else if (p.extension() == ".cpp" || p.extension() == ".h") {
            out.push_back(FromFsPath(p));
        }
    }
}

// ---- 프로젝트 ------------------------------------------------------------------------------------------------------

struct OpenDoc {
    std::string uri;
    std::string path;
    std::string text;
};

// 함께 컴파일하는 묶음 하나. 매니페스트가 있으면 스크립트 뿌리 폴더(매니페스트 폴더 바로 아래 폴더, 예: Game/X/Scripts)와
// 그 하위 폴더의 .loom 전부, 없으면 파일 하나(테스트 호스트)다. 모드 프로젝트는 기본 뿌리(baseDir) 위에 모드 폴더(dir)를 얹는다
struct ProjectEntry {
    std::string dir;  // 스크립트 뿌리 폴더(매니페스트가 없으면 파일의 폴더, 모드 프로젝트면 모드 스크립트 폴더)
    std::string baseDir;  // 모드 프로젝트일 때만: 그 아래 깔리는 기본 스크립트 뿌리(<매니페스트 폴더>/Scripts)
    std::string singleFile;  // 매니페스트가 없을 때만
    std::string manifestPath;
    fs::file_time_type manifestTime{};
    std::unique_ptr<Host> host;
    int tickRate = kDefaultTickRate;  // 매니페스트의 tickRate(없거나 못 읽으면 기본값)
    std::unique_ptr<FakeWorld> world;
    std::string hostError;
    Project project;
    bool dirty = true;
    bool diagnosticsDirty = true;
    std::set<std::string> published;  // 진단을 보낸 URI(비울 때 쓴다)
    // 모드 프로젝트일 때만: 게임과 같은 모드 순서로 앞 모드들을 얹어 본 이 모드의 대소문자 오류(CheckModOverlay)
    std::vector<ModOverlayIssue> modIssues;
    bool sitesScanned = false;
    std::map<std::string, HostSite, std::less<>> sites;
};

class Server {
public:
    Server(std::istream& in, std::ostream& out, const ServerOptions& options)
        : in_(in), out_(out), options_(options) {}

    int Run();

private:
    std::istream& in_;
    std::ostream& out_;
    ServerOptions options_;
    bool shutdown_ = false;
    bool exit_ = false;
    std::vector<std::string> roots_;
    std::vector<std::string> hostSourceDirs_;
    bool discovered_ = false;
    std::map<std::string, OpenDoc> docs_;                        // PathKey → 문서
    std::map<std::string, std::unique_ptr<ProjectEntry>> projects_;  // 폴더(또는 단일 파일) PathKey → 프로젝트

    bool ReadMessage(std::string& body);
    void Send(const std::string& json);
    void Respond(const JsonValue* id, const std::string& result) {
        Send(JObj({{"jsonrpc", JStr("2.0")}, {"id", IdText(id)}, {"result", result}}));
    }
    void RespondError(const JsonValue* id, int code, std::string_view message) {
        Send(JObj({{"jsonrpc", JStr("2.0")},
                   {"id", IdText(id)},
                   {"error", JObj({{"code", JNum(code)}, {"message", JStr(message)}})}}));
    }
    void Notify(std::string_view method, const std::string& params) {
        Send(JObj({{"jsonrpc", JStr("2.0")}, {"method", JStr(method)}, {"params", params}}));
    }
    void Log(std::string_view message) {
        Notify("window/logMessage", JObj({{"type", JNum(3)}, {"message", JStr(message)}}));
    }

    void Handle(const JsonValue& message);
    void Initialize(const JsonValue* id, const JsonValue* params);

    std::string FindManifest(const std::string& dir) const;
    ProjectEntry& ProjectFor(const std::string& path);
    ProjectEntry& ProjectAt(const std::string& dir, const std::string& baseDir, const std::string& manifestPath);
    std::vector<ProjectEntry*> ManifestProjects(ProjectEntry& entry);

    // 여러 프로젝트에 걸친 쓰인 자리 하나
    struct ProjectLocation {
        ProjectEntry* entry = nullptr;
        int file = -1;
        Position pos;
        int length = 0;
    };
    std::vector<ProjectLocation> ReferencesAcross(ProjectEntry& entry, int symbol, bool includeDeclaration);
    void EnsureBuilt(ProjectEntry& entry);
    void LoadHost(ProjectEntry& entry);
    // 층 폴더 하나의 .loom 목록: 디스크 파일과 그 폴더 아래 열린 문서(디스크에 아직 없어도), 점 폴더 제외. name 은 폴더 기준 상대 경로다
    std::vector<FolderEntry> ListLayer(const std::string& layerDir) const;
    void MarkDirty(const std::string& path);
    // path 가 어떤 모드 프로젝트의 Mods 폴더 아래면 그 Mods 의 모드 프로젝트를 모두 다시 묶는다(앞 모드의 파일 목록이 뒤 모드의
    // 대소문자 검사를 바꾼다). 파일 목록이 바뀔 수 있을 때만 부른다
    void MarkModsDirty(const std::string& path);
    void PublishDiagnostics();
    bool DiagnosticsPending() const;
    void DiscoverProjects();
    const HostSite* HostSiteOf(ProjectEntry& entry, const std::string& name);

    // 요청의 문서 → (프로젝트, 파일 번호, 자리). 못 찾으면 nullptr
    struct Target {
        ProjectEntry* entry = nullptr;
        int file = -1;
        Position pos;
    };
    Target TargetOf(const JsonValue* params);
    std::string UriOf(const ProjectEntry& entry, int file) const;
    std::string LocationJson(const ProjectEntry& entry, int file, Range range) const;

    std::string Hover(const JsonValue* params);
    std::string Definition(const JsonValue* params);
    std::string References(const JsonValue* params);
    std::string Highlight(const JsonValue* params);
    std::string DocumentSymbols(const JsonValue* params);
    std::string WorkspaceSymbols(const JsonValue* params);
    std::string Completion(const JsonValue* params);
    std::string SignatureHelp(const JsonValue* params);
    std::string PrepareRename(const JsonValue* params);
    void Rename(const JsonValue* id, const JsonValue* params);
    std::string SemanticTokensFull(const JsonValue* params);
};

bool Server::ReadMessage(std::string& body) {
    size_t length = 0;
    bool haveLength = false;
    std::string line;
    while (std::getline(in_, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            if (haveLength) {
                break;
            }
            continue;
        }
        std::string lower = Lower(line);
        if (lower.starts_with("content-length:")) {
            const char* p = line.c_str() + 15;
            while (*p == ' ' || *p == '\t') {
                p++;
            }
            if (!std::isdigit(static_cast<unsigned char>(*p))) {
                return false;
            }
            errno = 0;
            char* end = nullptr;
            unsigned long long parsed = std::strtoull(p, &end, 10);
            if (errno == ERANGE || end == p) {
                return false;
            }
            while (*end == ' ' || *end == '\t') {
                end++;
            }
            constexpr unsigned long long kMaxBodyBytes = 64ull * 1024ull * 1024ull;
            if (*end != '\0' || parsed > kMaxBodyBytes) {
                return false;
            }
            length = static_cast<size_t>(parsed);
            haveLength = true;
        }
    }
    if (!haveLength || !in_) {
        return false;
    }
    body.resize(length);
    in_.read(body.data(), static_cast<std::streamsize>(length));
    return static_cast<size_t>(in_.gcount()) == length;
}

void Server::Send(const std::string& json) {
    out_ << "Content-Length: " << json.size() << "\r\n\r\n" << json;
    out_.flush();
}

int Server::Run() {
    std::string body;
    while (!exit_ && ReadMessage(body)) {
        JsonValue message;
        std::string error;
        if (!ParseJson(body, message, error)) {
            Log("JSON 오류: " + error);
            continue;
        }
        Handle(message);
        if (exit_) {
            break;
        }
        if (options_.inputPending && options_.inputPending()) {
            continue;
        }
        // 타자 중에는 글자마다 컴파일하지 않는다: 잠시 입력이 없을 때만 진단을 낸다
        if (DiagnosticsPending()) {
            if (options_.waitForInput && options_.waitForInput(300)) {
                continue;
            }
            PublishDiagnostics();
        }
    }
    return exit_ && shutdown_ ? 0 : 1;
}

void Server::Handle(const JsonValue& message) {
    const JsonValue* id = message.Find("id");
    std::string method = GetString(&message, "method");
    const JsonValue* params = message.Find("params");
    if (method.empty()) {
        return;  // 응답(우리가 보낸 요청의 답)은 쓰지 않는다
    }
    bool request = id != nullptr;
    if (method == "initialize") {
        Initialize(id, params);
        return;
    }
    if (method == "shutdown") {
        shutdown_ = true;
        Respond(id, JNull());
        return;
    }
    if (method == "exit") {
        exit_ = true;
        return;
    }
    if (method == "textDocument/didOpen" || method == "textDocument/didChange") {
        const JsonValue* doc = Get(params, "textDocument");
        std::string uri = GetString(doc, "uri");
        std::string path = UriToPath(uri);
        std::string text;
        if (method == "textDocument/didOpen") {
            text = GetString(doc, "text");
        } else {
            const JsonValue* changes = Get(params, "contentChanges");
            if (!changes || !changes->IsArray() || changes->Items().empty()) {
                return;
            }
            text = GetString(&changes->Items().back(), "text");  // 전체 동기화라 마지막 변경이 전문이다
        }
        docs_[PathKey(path)] = {uri, path, std::move(text)};
        MarkDirty(path);
        if (method == "textDocument/didOpen") {
            MarkModsDirty(path);  // 디스크에 없는 새 파일이면 층의 파일 목록이 바뀐다
        }
        return;
    }
    if (method == "textDocument/didClose") {
        std::string path = UriToPath(GetString(Get(params, "textDocument"), "uri"));
        std::string key = PathKey(path);
        docs_.erase(key);
        bool erasedSingle = false;
        for (auto it = projects_.begin(); it != projects_.end(); ++it) {
            if (!it->second->singleFile.empty() && PathKey(it->second->singleFile) == key) {
                for (const std::string& pubUri : it->second->published) {
                    Notify("textDocument/publishDiagnostics",
                           JObj({{"uri", JStr(pubUri)}, {"diagnostics", "[]"}}));
                }
                projects_.erase(it);
                erasedSingle = true;
                break;
            }
        }
        if (!erasedSingle) {
            MarkDirty(path);
            MarkModsDirty(path);
        }
        return;
    }
    if (method == "workspace/didChangeWatchedFiles") {
        const JsonValue* changes = Get(params, "changes");
        for (size_t i = 0; changes && changes->IsArray() && i < changes->Items().size(); i++) {
            std::string path = UriToPath(GetString(&changes->Items()[i], "uri"));
            std::string key = PathKey(path);
            if (FileName(path) == "host_manifest.json") {
                for (auto& [projKey, entry] : projects_) {
                    if (PathKey(entry->manifestPath) == key) {
                        entry->manifestTime = {};
                        entry->dirty = entry->diagnosticsDirty = true;
                    }
                }
            } else if (!docs_.contains(key)) {
                std::string dirKey = PathKey(FromFsPath(ToFsPath(path).parent_path()));
                for (auto& [projKey, entry] : projects_) {
                    if (!entry->singleFile.empty()) {
                        if (PathKey(entry->singleFile) == key) {
                            entry->dirty = entry->diagnosticsDirty = true;
                        }
                    } else if (!entry->dir.empty()) {
                        if (UnderDir(dirKey, entry->dir) || (!entry->baseDir.empty() && UnderDir(dirKey, entry->baseDir))) {
                            entry->dirty = entry->diagnosticsDirty = true;
                        }
                    }
                }
                MarkModsDirty(path);
            }
        }
        return;
    }
    if (!request) {
        return;  // initialized, didSave, $/cancelRequest 등은 할 일이 없다
    }
    if (method == "textDocument/hover") {
        Respond(id, Hover(params));
    } else if (method == "textDocument/definition" || method == "textDocument/declaration") {
        Respond(id, Definition(params));
    } else if (method == "textDocument/references") {
        Respond(id, References(params));
    } else if (method == "textDocument/documentHighlight") {
        Respond(id, Highlight(params));
    } else if (method == "textDocument/documentSymbol") {
        Respond(id, DocumentSymbols(params));
    } else if (method == "workspace/symbol") {
        Respond(id, WorkspaceSymbols(params));
    } else if (method == "textDocument/completion") {
        Respond(id, Completion(params));
    } else if (method == "textDocument/signatureHelp") {
        Respond(id, SignatureHelp(params));
    } else if (method == "textDocument/prepareRename") {
        Respond(id, PrepareRename(params));
    } else if (method == "textDocument/rename") {
        Rename(id, params);
    } else if (method == "textDocument/semanticTokens/full") {
        Respond(id, SemanticTokensFull(params));
    } else {
        RespondError(id, kErrorMethodNotFound, "지원하지 않는 요청이다: " + method);
    }
}

void Server::Initialize(const JsonValue* id, const JsonValue* params) {
    if (const JsonValue* folders = Get(params, "workspaceFolders"); folders && folders->IsArray()) {
        for (const JsonValue& folder : folders->Items()) {
            roots_.push_back(UriToPath(GetString(&folder, "uri")));
        }
    }
    if (roots_.empty()) {
        if (std::string root = GetString(params, "rootUri"); !root.empty()) {
            roots_.push_back(UriToPath(root));
        }
    }
    if (const JsonValue* dirs = Get(Get(params, "initializationOptions"), "hostSourceDirs"); dirs && dirs->IsArray()) {
        for (const JsonValue& dir : dirs->Items()) {
            if (dir.IsString()) {
                hostSourceDirs_.push_back(NormalizePath(dir.AsString()));
            }
        }
    }
    std::vector<std::string> types;
    for (const char* t : kSemanticTypes) {
        types.push_back(JStr(t));
    }
    std::vector<std::string> modifiers;
    for (const char* m : kSemanticModifiers) {
        modifiers.push_back(JStr(m));
    }
    std::string capabilities = JObj({
        {"positionEncoding", JStr("utf-16")},
        {"textDocumentSync", JObj({{"openClose", JBool(true)}, {"change", JNum(1)}})},
        {"hoverProvider", JBool(true)},
        {"definitionProvider", JBool(true)},
        {"declarationProvider", JBool(true)},
        {"referencesProvider", JBool(true)},
        {"documentHighlightProvider", JBool(true)},
        {"documentSymbolProvider", JBool(true)},
        {"workspaceSymbolProvider", JBool(true)},
        {"completionProvider", JObj({{"triggerCharacters", JArr({JStr(".")})}, {"resolveProvider", JBool(false)}})},
        {"signatureHelpProvider",
         JObj({{"triggerCharacters", JArr({JStr("("), JStr(",")})}, {"retriggerCharacters", JArr({JStr(",")})}})},
        {"renameProvider", JObj({{"prepareProvider", JBool(true)}})},
        {"semanticTokensProvider",
         JObj({{"legend", JObj({{"tokenTypes", JArr(types)}, {"tokenModifiers", JArr(modifiers)}})},
               {"full", JBool(true)}})},
    });
    Respond(id, JObj({{"capabilities", capabilities},
                      {"serverInfo", JObj({{"name", JStr("loom")}, {"version", JStr("0.2.0")}})}}));
}

// 스크립트 폴더에서 위로 올라가며 host_manifest.json 을 찾는다(Game/X/Scripts → Game/X)
std::string Server::FindManifest(const std::string& dir) const {
    std::string current = dir;
    for (int depth = 0; depth < 4 && !current.empty(); depth++) {
        std::string candidate = current + "/host_manifest.json";
        std::error_code ec;
        if (fs::is_regular_file(ToFsPath(candidate), ec)) {
            return candidate;
        }
        std::string parent = ParentDir(current);
        if (parent == current) {
            break;
        }
        current = parent;
    }
    return {};
}

// 파일 폴더 dir 에서 매니페스트 폴더 바로 아래까지 올라간 폴더가 스크립트 뿌리다(Game/X/Scripts/Enemies → Game/X/Scripts).
// dir 가 매니페스트 폴더 자체면 그 폴더다
static std::string ScriptRootFor(const std::string& dir, const std::string& manifestPath) {
    const std::string manifestKey = PathKey(ParentDir(manifestPath));
    std::string current = dir;
    while (!current.empty() && PathKey(current) != manifestKey) {
        std::string parent = ParentDir(current);
        if (PathKey(parent) == manifestKey || parent == current) {
            return current;
        }
        current = parent;
    }
    return dir;
}

// 모드 스크립트 폴더 규약은 <매니페스트 폴더>/Mods/<모드>/Scripts 다. dir 에서 위로 올라가며 이 꼴의 폴더를 찾는다. 못 찾으면 빈 값이다
struct ModRoot {
    std::string scriptsDir;
    std::string manifestDir;
};

static ModRoot FindModRoot(const std::string& dir) {
    std::string current = dir;
    for (int depth = 0; depth < 8 && !current.empty(); depth++) {
        const std::string mods = ParentDir(ParentDir(current));
        const std::string manifestDir = ParentDir(mods);
        if (!manifestDir.empty() && Lower(FileName(current)) == "scripts" && Lower(FileName(mods)) == "mods") {
            std::error_code ec;
            if (fs::is_regular_file(ToFsPath(manifestDir + "/host_manifest.json"), ec)) {
                return {current, manifestDir};
            }
        }
        current = ParentDir(current);
    }
    return {};
}

ProjectEntry& Server::ProjectFor(const std::string& path) {
    // 모드 폴더 아래 파일은 기본 Scripts 위에 그 모드 하나를 얹은 프로젝트로 묶는다
    if (ModRoot mod = FindModRoot(ParentDir(path)); !mod.scriptsDir.empty()) {
        return ProjectAt(mod.scriptsDir, mod.manifestDir + "/Scripts", mod.manifestDir + "/host_manifest.json");
    }
    std::string manifest = FindManifest(ParentDir(path));
    if (!manifest.empty()) {
        return ProjectAt(ScriptRootFor(ParentDir(path), manifest), {}, manifest);
    }
    auto& slot = projects_[PathKey(path)];
    if (!slot) {
        slot = std::make_unique<ProjectEntry>();
        slot->dir = ParentDir(path);
        slot->singleFile = path;
    }
    return *slot;
}

// 스크립트 뿌리 폴더 dir 의 프로젝트(없으면 만든다). baseDir 은 모드 프로젝트일 때만 그 아래 깔리는 기본 뿌리다
ProjectEntry& Server::ProjectAt(const std::string& dir, const std::string& baseDir, const std::string& manifestPath) {
    auto& slot = projects_[PathKey(dir)];
    if (!slot) {
        slot = std::make_unique<ProjectEntry>();
        slot->dir = dir;
        slot->baseDir = baseDir;
        slot->manifestPath = manifestPath;
    }
    return *slot;
}

// 같은 매니페스트로 함께 도는 프로젝트 묶음: entry, 기본 뿌리(<매니페스트 폴더>/Scripts), 디스크의 모드 폴더(Mods/<모드>/Scripts)마다의
// 모드 프로젝트 순서다. entry 가 이 규약 밖(매니페스트가 없거나 기본 뿌리가 Scripts 가 아니다)이면 entry 하나다
std::vector<ProjectEntry*> Server::ManifestProjects(ProjectEntry& entry) {
    std::vector<ProjectEntry*> out{&entry};
    if (entry.manifestPath.empty()) {
        return out;
    }
    const std::string manifestDir = ParentDir(entry.manifestPath);
    const std::string baseDir = entry.baseDir.empty() ? entry.dir : entry.baseDir;
    if (PathKey(baseDir) != PathKey(manifestDir + "/Scripts")) {
        return out;
    }
    auto add = [&](ProjectEntry& e) {
        if (std::find(out.begin(), out.end(), &e) == out.end()) {
            out.push_back(&e);
        }
    };
    add(ProjectAt(baseDir, {}, entry.manifestPath));
    // 폴더 이름은 FindModRoot 처럼 대소문자를 가리지 않는다
    auto subdirs = [](const fs::path& dir) {
        std::vector<fs::path> found;
        std::error_code ec;
        for (const auto& item : fs::directory_iterator(dir, ec)) {
            std::error_code itemEc;
            if (item.is_directory(itemEc) && !itemEc) {
                found.push_back(item.path());
            }
        }
        std::sort(found.begin(), found.end());
        return found;
    };
    for (const fs::path& mods : subdirs(ToFsPath(manifestDir))) {
        if (Lower(FromFsPath(mods.filename())) != "mods") {
            continue;
        }
        for (const fs::path& mod : subdirs(mods)) {
            if (ShouldSkipDir(FromFsPath(mod.filename()))) {
                continue;
            }
            for (const fs::path& scripts : subdirs(mod)) {
                if (Lower(FromFsPath(scripts.filename())) == "scripts") {
                    add(ProjectAt(FromFsPath(scripts), baseDir, entry.manifestPath));
                }
            }
        }
    }
    return out;
}

void Server::MarkDirty(const std::string& path) {
    if (!path.ends_with(".loom")) {
        return;
    }
    ProjectEntry& entry = ProjectFor(path);
    entry.dirty = true;
    entry.diagnosticsDirty = true;
    // 기본 폴더 파일이 바뀌면 그 위에 모드를 얹은 프로젝트도 다시 묶는다
    for (auto& [key, other] : projects_) {
        if (!other->baseDir.empty() && UnderDir(path, other->baseDir)) {
            other->dirty = other->diagnosticsDirty = true;
        }
    }
}

void Server::MarkModsDirty(const std::string& path) {
    for (auto& [key, other] : projects_) {
        // 모드 프로젝트의 dir 은 <Mods>/<모드>/Scripts 다
        if (!other->baseDir.empty() && UnderDir(path, ParentDir(ParentDir(other->dir)))) {
            other->dirty = other->diagnosticsDirty = true;
        }
    }
}

std::vector<FolderEntry> Server::ListLayer(const std::string& layerDir) const {
    std::vector<FolderEntry> listed;
    std::string listError;
    ListFolderFiles(ToFsPath(layerDir), ".loom", "스크립트", listed, listError);
    const std::string dirKey = PathKey(layerDir) + "/";
    for (const auto& [key, doc] : docs_) {
        if (!key.starts_with(dirKey) || !doc.path.ends_with(".loom")) {
            continue;
        }
        const std::string rel = NormalizePath(doc.path).substr(dirKey.size());
        if (rel.starts_with('.') || rel.find("/.") != std::string::npos) {
            continue;
        }
        if (std::none_of(listed.begin(), listed.end(),
                         [&](const FolderEntry& f) { return PathKey(FromFsPath(f.path)) == key; })) {
            listed.push_back({ToFsPath(doc.path), rel});
        }
    }
    return listed;
}

void Server::LoadHost(ProjectEntry& entry) {
    if (entry.manifestPath.empty()) {
        if (!entry.host) {
            entry.host = std::make_unique<Host>();
            entry.world = std::make_unique<FakeWorld>();
            AddStandardLibrary(*entry.host);
            AddTestFunctions(*entry.host, nullptr, nullptr, entry.world.get());
        }
        return;
    }
    std::error_code ec;
    fs::file_time_type time = fs::last_write_time(ToFsPath(entry.manifestPath), ec);
    if (entry.host && !ec && time == entry.manifestTime) {
        return;
    }
    entry.manifestTime = time;
    entry.host = std::make_unique<Host>();
    entry.dirty = true;
    entry.diagnosticsDirty = true;
    entry.hostError.clear();
    entry.sitesScanned = false;
    entry.tickRate = kDefaultTickRate;
    std::string json;
    std::string error;
    if (!ReadFileText(entry.manifestPath, json)) {
        error = "열 수 없다";
    } else if (!entry.host->ImportManifestJson(json, &error, &entry.tickRate)) {
        entry.host = std::make_unique<Host>();
    }
    if (!error.empty()) {
        // 매니페스트를 못 읽어도 표준 라이브러리로는 분석한다
        AddStandardLibrary(*entry.host);
        entry.hostError = "호스트 매니페스트 오류(" + entry.manifestPath + "): " + error;
        Log(entry.hostError);
    }
}

void Server::EnsureBuilt(ProjectEntry& entry) {
    LoadHost(entry);
    if (!entry.dirty) {
        return;
    }
    entry.dirty = false;
    std::vector<std::string> paths;
    std::vector<int> pathLayers;
    if (!entry.singleFile.empty()) {
        paths.push_back(entry.singleFile);
        pathLayers.push_back(0);
    } else {
        // 게임 런타임(ScriptRuntime::LoadDirectory)과 같이 층(기본 뿌리, 모드 폴더)마다 하위 폴더까지 나열하고, 같은 상대 경로는
        // 위 층 것으로 바꿔 상대 경로 순서로 컴파일한다. 디스크에 아직 없는 열린 문서도 층 폴더 아래면 넣는다
        std::vector<std::string> layerDirs;
        if (!entry.baseDir.empty()) {
            layerDirs.push_back(entry.baseDir);
        }
        layerDirs.push_back(entry.dir);
        struct LspLayerEntry {
            std::filesystem::path path;
            std::string name;
            int layer = 0;
        };
        auto namesOf = [](const std::vector<FolderEntry>& files) {
            std::vector<std::string> names;
            names.reserve(files.size());
            for (const FolderEntry& f : files) {
                names.push_back(f.name);
            }
            return names;
        };
        std::vector<std::vector<LspLayerEntry>> layers;
        std::vector<std::vector<std::string>> layerNames;
        for (size_t layerIdx = 0; layerIdx < layerDirs.size(); layerIdx++) {
            std::vector<FolderEntry> listed = ListLayer(layerDirs[layerIdx]);
            layerNames.push_back(namesOf(listed));
            std::vector<LspLayerEntry>& dst = layers.emplace_back();
            dst.reserve(listed.size());
            const int layerNum = entry.baseDir.empty() ? 0 : static_cast<int>(layerIdx);
            for (FolderEntry& f : listed) {
                dst.push_back({std::move(f.path), std::move(f.name), layerNum});
            }
        }
        entry.modIssues.clear();
        if (!entry.baseDir.empty()) {
            // 대소문자 검사는 게임과 같은 모드 순서(ListModDirs, 모드 폴더 이름 순)로 이 모드 앞의 모드를 모두 얹어 본다. 분석은 오류가
            // 있어도 기본 위에 이 모드만 얹어 계속한다(편집이 되도록)
            // 이 모드의 자리는 경로로 찾는다(문서 URI 의 대소문자가 디스크 폴더 이름과 달라도 게임 순서를 따른다). 목록에 없으면(점으로
            // 시작하는 폴더처럼 게임이 읽지 않는 모드) 폴더 이름으로 견준다
            const std::string modDir = ParentDir(entry.dir);
            const std::string modName = FileName(modDir);
            std::vector<std::string> before;
            bool listed = false;
            for (const fs::path& other : ListModDirs(ToFsPath(ParentDir(entry.manifestPath)), "Scripts")) {
                std::string otherDir = FromFsPath(other);
                if (PathKey(ParentDir(otherDir)) == PathKey(modDir)) {
                    listed = true;
                    break;
                }
                before.push_back(std::move(otherDir));
            }
            if (!listed) {
                std::erase_if(before, [&](const std::string& d) { return !(FileName(ParentDir(d)) < modName); });
            }
            std::vector<std::vector<std::string>> checkLayers{layerNames[0]};
            for (const std::string& otherDir : before) {
                checkLayers.push_back(namesOf(ListLayer(otherDir)));
            }
            checkLayers.push_back(layerNames[1]);
            entry.modIssues = CheckModOverlay(checkLayers).back();
        }
        for (const LspLayerEntry& item : OverlayByName(std::move(layers))) {
            paths.push_back(FromFsPath(item.path));
            pathLayers.push_back(item.layer);
        }
    }
    std::vector<Project::FileInput> inputs;
    for (size_t i = 0; i < paths.size(); i++) {
        Project::FileInput input{paths[i], {}, pathLayers[i]};
        auto doc = docs_.find(PathKey(paths[i]));
        if (doc != docs_.end()) {
            input.text = doc->second.text;
        } else if (!ReadFileText(paths[i], input.text)) {
            continue;
        }
        inputs.push_back(std::move(input));
    }
    entry.project.Build(std::move(inputs), *entry.host, entry.tickRate);
    // 호스트 함수의 설명은 C++ 등록 자리 위의 주석에서 가져온다
    if (!entry.manifestPath.empty()) {
        for (int i = 0; i < entry.project.SymbolCount(); i++) {
            const Symbol& s = entry.project.Sym(i);
            if (s.file < 0 && s.doc.empty() &&
                (s.kind == SymbolKind::HostFunction || s.kind == SymbolKind::HostProperty ||
                 s.kind == SymbolKind::HostEnum)) {
                if (const HostSite* site = HostSiteOf(entry, s.name); site && !site->doc.empty()) {
                    entry.project.SetDoc(i, site->doc);
                }
            }
        }
    }
}

const HostSite* Server::HostSiteOf(ProjectEntry& entry, const std::string& name) {
    if (!entry.sitesScanned) {
        entry.sitesScanned = true;
        entry.sites.clear();
        // 호스트가 함수·enum 마다 등록 파일(source)을 남겼으면 그 파일에서만 찾는다. 매니페스트에서 읽은 source 는 매니페스트 폴더 기준
        // 상대 경로이고, 매니페스트 없는 테스트 호스트는 이 서버를 빌드한 자리의 절대 경로다. source 가 없거나 그 파일에서 못 찾은
        // 이름만 매니페스트 폴더 바로 아래와 loom.hostSourceDirs 를 훑는다(source 를 싣기 전에 만든 매니페스트)
        std::map<std::string, std::set<std::string, std::less<>>> byFile;  // 파일 → 그 파일에서 찾을 이름
        std::set<std::string, std::less<>> unsourced;
        auto place = [&](const std::string& symbol, const std::string& source) {
            fs::path file = ToFsPath(source);
            if (!source.empty() && file.is_relative() && !entry.manifestPath.empty()) {
                file = ToFsPath(ParentDir(entry.manifestPath)) / file;
            }
            if (source.empty() || file.is_relative()) {
                unsourced.insert(symbol);
            } else {
                byFile[FromFsPath(file.lexically_normal())].insert(symbol);
            }
        };
        if (entry.host) {
            for (size_t i = 0; i < entry.host->Size(); i++) {
                const HostFunction& fn = entry.host->At(static_cast<int>(i));
                place(fn.name, fn.source);
            }
            for (const HostEnum& e : entry.host->Enums()) {
                place(e.name, e.source);
            }
        }
        for (const auto& [file, names] : byFile) {
            std::map<std::string, HostSite, std::less<>> found = ScanHostSites({file}, names);
            for (const std::string& symbol : names) {
                if (auto it = found.find(symbol); it != found.end()) {
                    entry.sites.try_emplace(symbol, std::move(it->second));
                } else {
                    unsourced.insert(symbol);
                }
            }
        }
        if (!unsourced.empty()) {
            std::vector<std::string> files;
            if (!entry.manifestPath.empty()) {
                CollectSources(ToFsPath(ParentDir(entry.manifestPath)), 0, files);
            }
            for (const std::string& dir : hostSourceDirs_) {
                CollectSources(ToFsPath(dir), 2, files);
            }
            for (auto& [symbol, site] : ScanHostSites(files, unsourced)) {
                entry.sites.try_emplace(symbol, std::move(site));
            }
        }
    }
    auto it = entry.sites.find(name);
    return it == entry.sites.end() ? nullptr : &it->second;
}

bool Server::DiagnosticsPending() const {
    for (const auto& [key, entry] : projects_) {
        if (entry->diagnosticsDirty) {
            return true;
        }
    }
    return false;
}

void Server::PublishDiagnostics() {
    for (auto& [key, entryPtr] : projects_) {
        ProjectEntry& entry = *entryPtr;
        if (!entry.diagnosticsDirty) {
            continue;
        }
        entry.diagnosticsDirty = false;
        EnsureBuilt(entry);
        const Project& project = entry.project;
        // 모드 프로젝트는 모드 폴더 파일의 진단만 보낸다. 기본 폴더 파일은 기본 프로젝트가 맡고, 모드 때문에 기본 파일에서 난 오류는
        // 모드의 첫 파일 맨 앞에 "기본 스크립트 <상대 경로>:줄:칸" 으로 모은다
        auto own = [&](int file) { return entry.baseDir.empty() || UnderDir(project.File(file).path, entry.dir); };
        std::vector<std::string> baseErrors;
        std::map<int, std::vector<std::string>> byFile;
        for (const Diagnostic& d : project.Compile()) {
            int file = -1;
            for (int i = 0; i < project.FileCount(); i++) {
                if (project.File(i).path == d.file) {
                    file = i;
                    break;
                }
            }
            if (file < 0) {
                continue;
            }
            const SourceFile& f = project.File(file);
            if (!own(file)) {
                const std::string rel = f.path.size() > entry.baseDir.size() ? f.path.substr(entry.baseDir.size() + 1) : f.path;
                baseErrors.push_back("기본 스크립트 " + rel + ":" + std::to_string(d.line) + ":" + std::to_string(d.column) + ": " +
                                     d.message);
                continue;
            }
            // 오류 자리의 토큰을 밑줄 범위로 쓴다
            Position start{std::max(d.line, 1), std::max(d.column, 1)};
            Position end{start.line, start.column + 1};
            auto tok = std::lower_bound(f.tokens.begin(), f.tokens.end(), start,
                                        [](const Token& t, Position p) { return TokenStart(t) < p; });
            if (tok != f.tokens.end() && TokenStart(*tok) == start && tok->kind != TokenKind::Eof &&
                tok->kind != TokenKind::Error) {
                end = TokenEnd(*tok);
            }
            byFile[file].push_back(JObj({{"range", JRange(f, {start, end})},
                                         {"severity", JNum(1)},
                                         {"source", JStr("loom")},
                                         {"message", JStr(d.message)}}));
        }
        // 대소문자 오류는 그 모드 파일의 첫 줄 맨 앞에 둔다
        for (const ModOverlayIssue& issue : entry.modIssues) {
            const std::string path = entry.dir + "/" + issue.file;
            int file = -1;
            for (int i = 0; i < project.FileCount() && file < 0; i++) {
                file = project.File(i).path == path ? i : -1;
            }
            for (int i = 0; i < project.FileCount() && file < 0; i++) {
                file = PathKey(project.File(i).path) == PathKey(path) ? i : -1;
            }
            if (file >= 0) {
                byFile[file].push_back(JObj({{"range", JRange(project.File(file), {{1, 1}, {1, 1}})},
                                             {"severity", JNum(1)},
                                             {"source", JStr("loom")},
                                             {"message", JStr(issue.message)}}));
            }
        }
        std::set<std::string> now;
        for (int i = 0; i < project.FileCount(); i++) {
            if (!own(i)) {
                continue;
            }
            if (!baseErrors.empty()) {
                for (const std::string& message : baseErrors) {
                    byFile[i].push_back(JObj({{"range", JRange(project.File(i), {{1, 1}, {1, 1}})},
                                              {"severity", JNum(1)},
                                              {"source", JStr("loom")},
                                              {"message", JStr(message)}}));
                }
                baseErrors.clear();
            }
            std::string uri = UriOf(entry, i);
            now.insert(uri);
            Notify("textDocument/publishDiagnostics",
                   JObj({{"uri", JStr(uri)}, {"diagnostics", JArr(byFile[i])}}));
        }
        for (const std::string& uri : entry.published) {
            if (!now.contains(uri)) {
                Notify("textDocument/publishDiagnostics", JObj({{"uri", JStr(uri)}, {"diagnostics", "[]"}}));
            }
        }
        entry.published = std::move(now);
    }
}

std::string Server::UriOf(const ProjectEntry& entry, int file) const {
    const std::string& path = entry.project.File(file).path;
    auto doc = docs_.find(PathKey(path));
    return doc != docs_.end() ? doc->second.uri : PathToUri(path);
}

std::string Server::LocationJson(const ProjectEntry& entry, int file, Range range) const {
    return JObj({{"uri", JStr(UriOf(entry, file))}, {"range", JRange(entry.project.File(file), range)}});
}

Server::Target Server::TargetOf(const JsonValue* params) {
    Target target;
    std::string path = UriToPath(GetString(Get(params, "textDocument"), "uri"));
    if (!path.ends_with(".loom")) {
        return target;
    }
    ProjectEntry& entry = ProjectFor(path);
    EnsureBuilt(entry);
    std::string key = PathKey(path);
    for (int i = 0; i < entry.project.FileCount(); i++) {
        if (PathKey(entry.project.File(i).path) == key) {
            target.entry = &entry;
            target.file = i;
            break;
        }
    }
    if (target.entry) {
        const JsonValue* pos = Get(params, "position");
        target.pos = FromLsp(entry.project.File(target.file), GetInt(pos, "line"), GetInt(pos, "character"));
    }
    return target;
}

std::string Server::Hover(const JsonValue* params) {
    Target t = TargetOf(params);
    if (!t.entry) {
        return JNull();
    }
    std::optional<HoverResult> hover = t.entry->project.Hover(t.file, t.pos);
    if (!hover) {
        return JNull();
    }
    return JObj({{"contents", JObj({{"kind", JStr("markdown")}, {"value", JStr(hover->markdown)}})},
                 {"range", JRange(t.entry->project.File(t.file), hover->range)}});
}

std::string Server::Definition(const JsonValue* params) {
    Target t = TargetOf(params);
    if (!t.entry) {
        return JNull();
    }
    const Project& project = t.entry->project;
    int id = project.SymbolAt(t.file, t.pos);
    if (id < 0) {
        return JNull();
    }
    const Symbol& s = project.Sym(id);
    if (s.file >= 0) {
        return LocationJson(*t.entry, s.file, NameRange(s.pos, s.length));
    }
    if (s.kind == SymbolKind::HostFunction || s.kind == SymbolKind::HostProperty || s.kind == SymbolKind::HostEnum) {
        if (const HostSite* site = HostSiteOf(*t.entry, s.name)) {
            // C++ 파일은 분석하지 않으므로 UTF-16 칸을 그 줄에서 직접 센다
            std::string text;
            int character = site->column - 1;
            if (ReadFileText(site->path, text)) {
                SourceFile f;
                f.text = std::move(text);
                f.lineStarts.push_back(0);
                for (size_t k = 0; k < f.text.size(); k++) {
                    if (f.text[k] == '\n') {
                        f.lineStarts.push_back(k + 1);
                    }
                }
                character = Utf16Column(f, {site->line, site->column});
            }
            std::string pos = JObj({{"line", JNum(site->line - 1)}, {"character", JNum(character)}});
            std::string end = JObj({{"line", JNum(site->line - 1)},
                                    {"character", JNum(character + static_cast<int64_t>(s.name.size()))}});
            return JObj({{"uri", JStr(PathToUri(site->path))}, {"range", JObj({{"start", pos}, {"end", end}})}});
        }
    }
    return JNull();
}

// 프로젝트가 달라도 같은 선언을 가리키는 이름 경로(바깥 선언부터 "종류:네임스페이스.이름/"). 맨 바깥 공용 선언과 그 아래 이름으로
// 가리는 선언(스크립트 멤버·상태·시그널, record 필드, enum 멤버)만 만든다. 지역·인자·맨 바깥 private 아래는 이름으로 가를 수 없어
// 빈 값이다. private 스크립트 멤버는 같은 이름의 공용 멤버와 갈리게 표시(!)를 붙인다
static std::string NameKey(const Project& project, int id) {
    std::string key;
    for (int depth = 0; id >= 0; depth++) {
        const Symbol& s = project.Sym(id);
        if (depth >= 16 || s.file < 0 || (s.isPrivate && s.parent < 0) || s.kind == SymbolKind::Local ||
            s.kind == SymbolKind::Param || s.kind == SymbolKind::Handler) {
            return {};
        }
        key.insert(0, std::to_string(static_cast<int>(s.kind)) + (s.isPrivate ? "!" : ":") + s.ns + "." + s.name + "/");
        id = s.parent;
    }
    return key;
}

// from 의 선언 root 와 같은 선언을 other 에서 찾는다. root 의 파일이 other 에도 있으면 그 자리의 선언이고, 없으면 byName 일 때만
// 이름 경로가 같은 선언이다(모드가 같은 상대 경로의 파일을 통째로 바꾼 경우)
static std::vector<int> SameDeclarations(const Project& from, int root, const Project& other, bool byName) {
    std::vector<int> out;
    const Symbol& s = from.Sym(root);
    const std::string pathKey = PathKey(from.File(s.file).path);
    for (int f = 0; f < other.FileCount(); f++) {
        if (PathKey(other.File(f).path) == pathKey) {
            const int id = other.SymbolAt(f, s.pos);
            if (id >= 0 && other.Sym(id).name == s.name && other.Sym(id).kind == s.kind) {
                out.push_back(id);
            }
            return out;
        }
    }
    const std::string key = byName ? NameKey(from, root) : std::string();
    if (key.empty()) {
        return out;
    }
    for (int i = 0; i < other.SymbolCount(); i++) {
        if (other.Sym(i).name == s.name && NameKey(other, i) == key) {
            out.push_back(i);
        }
    }
    return out;
}

// symbol 이 쓰인 자리를 entry 와 같은 매니페스트의 기본·모드 프로젝트 모두에서 모은다(entry 것이 먼저, 같은 파일 자리는 한 번).
// 모드는 기본 폴더 파일을 함께 컴파일하므로 기본 파일에 선언한 이름을 모드가 쓴 자리도 함께 바뀌어야 한다.
// 모드 폴더에만 있는 파일의 선언(모드가 바꾼 기본 파일 것은 빼고)은 그 모드 안의 이름이라 다른 모드의 같은 이름과 묶지 않는다
std::vector<Server::ProjectLocation> Server::ReferencesAcross(ProjectEntry& entry, int symbol, bool includeDeclaration) {
    std::vector<ProjectLocation> out;
    std::set<std::pair<std::string, Position>> seen;
    auto collect = [&](ProjectEntry& e, int id) {
        for (const SymbolLocation& loc : e.project.References(id, includeDeclaration)) {
            if (seen.insert({PathKey(e.project.File(loc.file).path), loc.pos}).second) {
                out.push_back({&e, loc.file, loc.pos, loc.length});
            }
        }
    };
    if (symbol < 0) {
        return out;
    }
    collect(entry, symbol);
    // 다른 프로젝트에서는 묶음 뿌리(스크립트 멤버는 가장 위 조상의 멤버)로 찾는다. 모드에만 있는 자손 멤버도 묶음이 기본 파일의
    // 조상 멤버까지 바꾸므로 뿌리의 파일로 다른 모드까지 넓힐지 정한다
    const std::vector<int> group = entry.project.NameGroup(symbol);
    const int root = group.empty() ? -1 : group.front();
    if (root < 0 || entry.project.Sym(root).file < 0) {
        return out;
    }
    std::vector<ProjectEntry*> projects = ManifestProjects(entry);
    for (ProjectEntry* other : projects) {
        if (other != &entry) {
            EnsureBuilt(*other);
        }
    }
    const std::string& declPath = entry.project.File(entry.project.Sym(root).file).path;
    bool shared = entry.baseDir.empty() || !UnderDir(declPath, entry.dir);
    if (!shared) {
        const std::string baseKey = PathKey(entry.baseDir) + PathKey(declPath).substr(PathKey(entry.dir).size());
        for (ProjectEntry* other : projects) {
            for (int f = 0; other->baseDir.empty() && f < other->project.FileCount(); f++) {
                shared |= PathKey(other->project.File(f).path) == baseKey;
            }
        }
    }
    for (ProjectEntry* other : projects) {
        if (other == &entry) {
            continue;
        }
        for (int id : SameDeclarations(entry.project, root, other->project, shared)) {
            collect(*other, id);
        }
    }
    return out;
}

std::string Server::References(const JsonValue* params) {
    Target t = TargetOf(params);
    if (!t.entry) {
        return JNull();
    }
    int id = t.entry->project.SymbolAt(t.file, t.pos);
    const JsonValue* include = Get(Get(params, "context"), "includeDeclaration");
    std::vector<std::string> out;
    for (const ProjectLocation& loc : ReferencesAcross(*t.entry, id, include == nullptr || include->AsBool())) {
        out.push_back(LocationJson(*loc.entry, loc.file, NameRange(loc.pos, loc.length)));
    }
    return JArr(out);
}

std::string Server::Highlight(const JsonValue* params) {
    Target t = TargetOf(params);
    if (!t.entry) {
        return JNull();
    }
    const Project& project = t.entry->project;
    int id = project.SymbolAt(t.file, t.pos);
    std::vector<std::string> out;
    for (const SymbolLocation& loc : project.References(id, true)) {
        if (loc.file == t.file) {
            out.push_back(JObj({{"range", JRange(project.File(t.file), NameRange(loc.pos, loc.length))},
                                {"kind", JNum(loc.declaration ? 3 : 2)}}));
        }
    }
    return JArr(out);
}

std::string Server::DocumentSymbols(const JsonValue* params) {
    Target t = TargetOf(params);
    if (!t.entry) {
        return JNull();
    }
    const SourceFile& f = t.entry->project.File(t.file);
    std::function<std::string(const OutlineItem&)> convert = [&](const OutlineItem& item) {
        std::vector<std::string> children;
        for (const OutlineItem& child : item.children) {
            children.push_back(convert(child));
        }
        return JObj({{"name", JStr(item.name)},
                     {"detail", item.detail.empty() ? std::string() : JStr(item.detail)},
                     {"kind", JNum(LspSymbolKind(item.kind))},
                     {"range", JRange(f, item.range)},
                     {"selectionRange", JRange(f, item.selection)},
                     {"children", JArr(children)}});
    };
    std::vector<std::string> out;
    for (const OutlineItem& item : t.entry->project.Outline(t.file)) {
        out.push_back(convert(item));
    }
    return JArr(out);
}

// 작업 영역에서 매니페스트가 붙은 스크립트 폴더를 찾아 프로젝트로 연다(처음 한 번)
void Server::DiscoverProjects() {
    if (discovered_) {
        return;
    }
    discovered_ = true;
    int budget = 3000;
    std::function<void(const fs::path&, int)> walk = [&](const fs::path& dir, int depth) {
        std::error_code ec;
        std::vector<fs::path> subdirs;
        std::string firstLoom;
        for (const auto& item : fs::directory_iterator(dir, ec)) {
            if (--budget < 0) {
                return;
            }
            std::string name = FromFsPath(item.path().filename());
            std::error_code itemEc;
            if (item.is_directory(itemEc) && !itemEc) {
                if (!ShouldSkipDir(name)) {
                    subdirs.push_back(item.path());
                }
            } else if (!itemEc && firstLoom.empty() && item.path().extension() == ".loom") {
                firstLoom = FromFsPath(item.path());
            }
        }
        if (!firstLoom.empty() &&
            (!FindModRoot(ParentDir(firstLoom)).scriptsDir.empty() || !FindManifest(ParentDir(firstLoom)).empty())) {
            ProjectFor(firstLoom);
        }
        if (depth > 0) {
            std::sort(subdirs.begin(), subdirs.end());
            for (const fs::path& sub : subdirs) {
                walk(sub, depth - 1);
            }
        }
    };
    for (const std::string& root : roots_) {
        walk(ToFsPath(root), 4);
    }
}

std::string Server::WorkspaceSymbols(const JsonValue* params) {
    DiscoverProjects();
    std::string query = GetString(params, "query");
    std::vector<std::string> out;
    for (auto& [key, entryPtr] : projects_) {
        ProjectEntry& entry = *entryPtr;
        if (entry.manifestPath.empty()) {
            continue;
        }
        EnsureBuilt(entry);
        const Project& project = entry.project;
        for (int id : project.FindSymbols(query)) {
            const Symbol& s = project.Sym(id);
            if (!entry.baseDir.empty() && !UnderDir(project.File(s.file).path, entry.dir)) {
                continue;  // 모드 프로젝트에 깔린 기본 파일의 기호는 기본 프로젝트가 낸다
            }
            std::string container = s.parent >= 0 ? project.Sym(s.parent).name : std::string();
            out.push_back(JObj({{"name", JStr(s.name)},
                                {"kind", JNum(LspSymbolKind(s.kind))},
                                {"containerName", container.empty() ? std::string() : JStr(container)},
                                {"location", LocationJson(entry, s.file, NameRange(s.pos, s.length))}}));
            if (out.size() >= 500) {
                return JArr(out);
            }
        }
    }
    return JArr(out);
}

std::string Server::Completion(const JsonValue* params) {
    Target t = TargetOf(params);
    if (!t.entry) {
        return JNull();
    }
    std::vector<std::string> items;
    for (const CompletionItem& item : t.entry->project.Complete(t.file, t.pos)) {
        items.push_back(JObj({
            {"label", JStr(item.label)},
            {"kind", JNum(LspCompletionKind(item.kind))},
            {"detail", item.detail.empty() ? std::string() : JStr(item.detail)},
            {"documentation", item.documentation.empty()
                                  ? std::string()
                                  : JObj({{"kind", JStr("markdown")}, {"value", JStr(item.documentation)}})},
            {"insertText", item.insertText.empty() ? std::string() : JStr(item.insertText)},
            {"insertTextFormat", JNum(item.snippet ? 2 : 1)},
            {"sortText", item.sortText.empty() ? std::string() : JStr(item.sortText)},
            {"command", item.triggerSignature ? JObj({{"title", JStr("인자 도움말")},
                                                      {"command", JStr("editor.action.triggerParameterHints")}})
                                              : std::string()},
        }));
    }
    return JObj({{"isIncomplete", JBool(false)}, {"items", JArr(items)}});
}

std::string Server::SignatureHelp(const JsonValue* params) {
    Target t = TargetOf(params);
    if (!t.entry) {
        return JNull();
    }
    std::optional<SignatureResult> sig = t.entry->project.Signature(t.file, t.pos);
    if (!sig) {
        return JNull();
    }
    // 인자 범위는 label 안의 UTF-16 칸으로 보낸다
    auto units = [&](size_t bytes) {
        int count = 0;
        for (size_t i = 0; i < bytes && i < sig->label.size();) {
            int len = Utf8SequenceLength(static_cast<unsigned char>(sig->label[i]));
            count += len == 4 ? 2 : 1;
            i += static_cast<size_t>(len);
        }
        return count;
    };
    std::vector<std::string> parameters;
    for (const auto& [start, end] : sig->params) {
        parameters.push_back(JObj({{"label", JArr({JNum(units(start)), JNum(units(end))})}}));
    }
    std::string signature = JObj({{"label", JStr(sig->label)},
                                  {"documentation", JObj({{"kind", JStr("markdown")}, {"value", JStr(sig->documentation)}})},
                                  {"parameters", JArr(parameters)}});
    return JObj({{"signatures", JArr({signature})},
                 {"activeSignature", JNum(0)},
                 {"activeParameter", JNum(sig->activeParameter)}});
}

std::string Server::PrepareRename(const JsonValue* params) {
    Target t = TargetOf(params);
    if (!t.entry) {
        return JNull();
    }
    Range range;
    int id = t.entry->project.SymbolAt(t.file, t.pos, &range);
    if (!t.entry->project.CanRename(id)) {
        return JNull();
    }
    return JObj({{"range", JRange(t.entry->project.File(t.file), range)},
                 {"placeholder", JStr(t.entry->project.Sym(id).name)}});
}

void Server::Rename(const JsonValue* id, const JsonValue* params) {
    Target t = TargetOf(params);
    std::string newName = GetString(params, "newName");
    if (!t.entry) {
        Respond(id, JNull());
        return;
    }
    const Project& project = t.entry->project;
    int symbol = project.SymbolAt(t.file, t.pos);
    if (!project.CanRename(symbol)) {
        RespondError(id, kErrorRequestFailed, "이 이름은 바꿀 수 없다(호스트·내장 이름이거나 이름이 아닌 자리)");
        return;
    }
    if (!IsIdentifier(newName)) {
        RespondError(id, kErrorInvalidParams, "올바른 이름이 아니다: " + newName);
        return;
    }
    // 파일 PathKey → (URI, 고칠 자리). 같은 매니페스트의 기본·모드 프로젝트 파일을 함께 고친다
    std::map<std::string, std::pair<std::string, std::vector<std::string>>> edits;
    for (const ProjectLocation& loc : ReferencesAcross(*t.entry, symbol, true)) {
        const SourceFile& file = loc.entry->project.File(loc.file);
        auto& [uri, list] = edits[PathKey(file.path)];
        uri = UriOf(*loc.entry, loc.file);
        list.push_back(JObj({{"range", JRange(file, NameRange(loc.pos, loc.length))}, {"newText", JStr(newName)}}));
    }
    std::vector<std::pair<std::string, std::string>> changes;
    for (const auto& [key, edit] : edits) {
        changes.emplace_back(edit.first, JArr(edit.second));
    }
    Respond(id, JObj({{"changes", JObjDynamic(changes)}}));
}

std::string Server::SemanticTokensFull(const JsonValue* params) {
    std::string path = UriToPath(GetString(Get(params, "textDocument"), "uri"));
    Target t;
    if (path.ends_with(".loom")) {
        ProjectEntry& entry = ProjectFor(path);
        EnsureBuilt(entry);
        for (int i = 0; i < entry.project.FileCount(); i++) {
            if (PathKey(entry.project.File(i).path) == PathKey(path)) {
                t.entry = &entry;
                t.file = i;
            }
        }
    }
    if (!t.entry) {
        return JNull();
    }
    const SourceFile& f = t.entry->project.File(t.file);
    // 줄·칸을 앞 토큰과의 차이로 적는다(LSP 시맨틱 토큰 인코딩)
    std::string data = "[";
    int prevLine = 0;
    int prevChar = 0;
    bool first = true;
    for (const SemanticToken& token : t.entry->project.SemanticTokens(t.file)) {
        int line = token.pos.line - 1;
        int character = Utf16Column(f, token.pos);
        int length = Utf16Column(f, {token.pos.line, token.pos.column + token.length}) - character;
        int deltaLine = line - prevLine;
        int deltaChar = deltaLine == 0 ? character - prevChar : character;
        if (!first) {
            data += ',';
        }
        first = false;
        data += std::to_string(deltaLine) + "," + std::to_string(deltaChar) + "," + std::to_string(length) + "," +
                std::to_string(token.type) + "," + std::to_string(token.modifiers);
        prevLine = line;
        prevChar = character;
    }
    data += "]";
    return JObj({{"data", data}});
}

}  // namespace

int RunServer(std::istream& in, std::ostream& out, const ServerOptions& options) {
    Server server(in, out, options);
    return server.Run();
}

}  // namespace loom::lsp
