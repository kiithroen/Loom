#include "Framework/Ldtk.h"

#include <cmath>
#include <utility>

namespace framework::ldtk {

namespace {

// 읽기 도우미. 실패하면 error 에 "경로: 까닭"을 넣고 false 를 돌려준다
struct Reader {
    std::string error;

    bool Fail(const std::string& path, const std::string& reason) {
        error = path.empty() ? reason : path + ": " + reason;
        return false;
    }

    const JsonValue* Require(const JsonValue& obj, const char* key, const std::string& path) {
        const JsonValue* v = obj.Find(key);
        if (v == nullptr) {
            Fail(path, std::string(key) + " 가 없다");
        }
        return v;
    }

    bool ReadString(const JsonValue& obj, const char* key, const std::string& path, std::string& out) {
        const JsonValue* v = Require(obj, key, path);
        if (v == nullptr) {
            return false;
        }
        if (!v->IsString()) {
            return Fail(path, std::string(key) + " 가 문자열이 아니다");
        }
        out = v->AsString();
        return true;
    }

    bool ReadInt(const JsonValue& obj, const char* key, const std::string& path, int& out) {
        const JsonValue* v = Require(obj, key, path);
        if (v == nullptr) {
            return false;
        }
        if (!v->GetInt(out)) {
            return Fail(path, std::string(key) + " 가 정수가 아니다");
        }
        return true;
    }

    const JsonValue* ReadArray(const JsonValue& obj, const char* key, const std::string& path) {
        const JsonValue* v = Require(obj, key, path);
        if (v == nullptr) {
            return nullptr;
        }
        if (!v->IsArray()) {
            Fail(path, std::string(key) + " 가 배열이 아니다");
            return nullptr;
        }
        return v;
    }

    bool ReadIntPair(const JsonValue& obj, const char* key, const std::string& path, int& x, int& y) {
        const JsonValue* v = Require(obj, key, path);
        if (v == nullptr) {
            return false;
        }
        if (!v->IsArray() || v->Items().size() != 2 || !v->Items()[0].GetInt(x) || !v->Items()[1].GetInt(y)) {
            return Fail(path, std::string(key) + " 가 [x, y] 정수 배열이 아니다");
        }
        return true;
    }

    bool ReadNumberPair(const JsonValue& obj, const char* key, const std::string& path, float& x, float& y) {
        const JsonValue* v = Require(obj, key, path);
        if (v == nullptr) {
            return false;
        }
        if (!v->IsArray() || v->Items().size() != 2 || !v->Items()[0].IsNumber() || !v->Items()[1].IsNumber()) {
            return Fail(path, std::string(key) + " 가 [x, y] 숫자 배열이 아니다");
        }
        x = static_cast<float>(v->Items()[0].AsNumber());
        y = static_cast<float>(v->Items()[1].AsNumber());
        return true;
    }

    bool ReadLayerType(const JsonValue& obj, const char* key, const std::string& path, LayerType& out) {
        std::string name;
        if (!ReadString(obj, key, path, name)) {
            return false;
        }
        if (name == "IntGrid") {
            out = LayerType::IntGrid;
        } else if (name == "Entities") {
            out = LayerType::Entities;
        } else if (name == "Tiles") {
            out = LayerType::Tiles;
        } else if (name == "AutoLayer") {
            out = LayerType::AutoLayer;
        } else {
            return Fail(path, "모르는 레이어 종류 '" + name + "'");
        }
        return true;
    }

    bool ReadFields(const JsonValue& obj, const std::string& path, std::vector<Field>& out) {
        const JsonValue* list = ReadArray(obj, "fieldInstances", path);
        if (list == nullptr) {
            return false;
        }
        for (size_t i = 0; i < list->Items().size(); ++i) {
            const JsonValue& item = list->Items()[i];
            const std::string where = path + ".fieldInstances[" + std::to_string(i) + "]";
            if (!item.IsObject()) {
                return Fail(where, "객체가 아니다");
            }
            Field field;
            if (!ReadString(item, "__identifier", where, field.identifier) || !ReadString(item, "__type", where, field.type)) {
                return false;
            }
            const JsonValue* value = Require(item, "__value", where);
            if (value == nullptr) {
                return false;
            }
            field.value = *value;
            out.push_back(std::move(field));
        }
        return true;
    }

    bool ReadLayerDef(const JsonValue& obj, const std::string& path, LayerDef& out) {
        if (!obj.IsObject()) {
            return Fail(path, "객체가 아니다");
        }
        if (!ReadInt(obj, "uid", path, out.uid) || !ReadString(obj, "identifier", path, out.identifier) ||
            !ReadLayerType(obj, "__type", path, out.type) || !ReadInt(obj, "gridSize", path, out.gridSize)) {
            return false;
        }
        const JsonValue* values = obj.Find("intGridValues");
        if (values == nullptr || values->IsNull()) {
            return true;
        }
        if (!values->IsArray()) {
            return Fail(path, "intGridValues 가 배열이 아니다");
        }
        for (size_t i = 0; i < values->Items().size(); ++i) {
            const JsonValue& item = values->Items()[i];
            const std::string where = path + ".intGridValues[" + std::to_string(i) + "]";
            if (!item.IsObject()) {
                return Fail(where, "객체가 아니다");
            }
            IntGridValue value;
            if (!ReadInt(item, "value", where, value.value)) {
                return false;
            }
            const JsonValue* id = Require(item, "identifier", where);
            if (id == nullptr) {
                return false;
            }
            if (id->IsString()) {
                value.identifier = id->AsString();
            } else if (!id->IsNull()) {
                return Fail(where, "identifier 가 문자열이 아니다");
            }
            out.intGridValues.push_back(std::move(value));
        }
        return true;
    }

    bool ReadEntity(const JsonValue& obj, const std::string& path, Entity& out) {
        if (!obj.IsObject()) {
            return Fail(path, "객체가 아니다");
        }
        return ReadString(obj, "__identifier", path, out.identifier) && ReadString(obj, "iid", path, out.iid) &&
               ReadIntPair(obj, "px", path, out.pxX, out.pxY) && ReadNumberPair(obj, "__pivot", path, out.pivotX, out.pivotY) &&
               ReadInt(obj, "width", path, out.width) && ReadInt(obj, "height", path, out.height) &&
               ReadIntPair(obj, "__grid", path, out.gridX, out.gridY) && ReadFields(obj, path, out.fields);
    }

    bool ReadLayer(const JsonValue& obj, const std::string& path, Layer& out) {
        if (!obj.IsObject()) {
            return Fail(path, "객체가 아니다");
        }
        int offsetX = 0;
        int offsetY = 0;
        if (!ReadString(obj, "__identifier", path, out.identifier) || !ReadLayerType(obj, "__type", path, out.type) ||
            !ReadInt(obj, "layerDefUid", path, out.defUid) || !ReadInt(obj, "__gridSize", path, out.gridSize) ||
            !ReadInt(obj, "__cWid", path, out.cellWidth) || !ReadInt(obj, "__cHei", path, out.cellHeight) ||
            !ReadInt(obj, "__pxTotalOffsetX", path, offsetX) || !ReadInt(obj, "__pxTotalOffsetY", path, offsetY)) {
            return false;
        }
        if (offsetX != 0 || offsetY != 0) {
            return Fail(path, "레이어 오프셋은 지원하지 않는다");
        }
        if (out.type == LayerType::IntGrid) {
            const JsonValue* csv = ReadArray(obj, "intGridCsv", path);
            if (csv == nullptr) {
                return false;
            }
            const long long expected = static_cast<long long>(out.cellWidth) * out.cellHeight;
            if (expected < 0 || static_cast<long long>(csv->Items().size()) != expected) {
                return Fail(path, "intGridCsv 칸 수(" + std::to_string(csv->Items().size()) + ")가 __cWid × __cHei(" +
                                      std::to_string(expected) + ")와 다르다");
            }
            out.intGrid.reserve(csv->Items().size());
            for (const JsonValue& cell : csv->Items()) {
                int value = 0;
                if (!cell.GetInt(value)) {
                    return Fail(path, "intGridCsv 에 정수가 아닌 값이 있다");
                }
                out.intGrid.push_back(value);
            }
        } else if (out.type == LayerType::Entities) {
            const JsonValue* list = ReadArray(obj, "entityInstances", path);
            if (list == nullptr) {
                return false;
            }
            for (size_t i = 0; i < list->Items().size(); ++i) {
                Entity entity;
                if (!ReadEntity(list->Items()[i], path + ".entityInstances[" + std::to_string(i) + "]", entity)) {
                    return false;
                }
                out.entities.push_back(std::move(entity));
            }
        }
        return true;
    }

    bool ReadLevel(const JsonValue& obj, const std::string& path, Level& out) {
        if (!obj.IsObject()) {
            return Fail(path, "객체가 아니다");
        }
        if (!ReadString(obj, "identifier", path, out.identifier) || !ReadString(obj, "iid", path, out.iid) ||
            !ReadInt(obj, "worldX", path, out.worldX) || !ReadInt(obj, "worldY", path, out.worldY) ||
            !ReadInt(obj, "pxWid", path, out.pxWidth) || !ReadInt(obj, "pxHei", path, out.pxHeight) ||
            !ReadFields(obj, path, out.fields)) {
            return false;
        }
        const JsonValue* layers = Require(obj, "layerInstances", path);
        if (layers == nullptr) {
            return false;
        }
        if (layers->IsNull()) {
            return Fail(path, "layerInstances 가 없다(레벨을 따로 저장한 프로젝트는 지원하지 않는다)");
        }
        if (!layers->IsArray()) {
            return Fail(path, "layerInstances 가 배열이 아니다");
        }
        for (size_t i = 0; i < layers->Items().size(); ++i) {
            Layer layer;
            if (!ReadLayer(layers->Items()[i], path + ".layerInstances[" + std::to_string(i) + "]", layer)) {
                return false;
            }
            out.layers.push_back(std::move(layer));
        }
        return true;
    }

    bool ReadProject(const JsonValue& root, Project& out) {
        if (!root.IsObject()) {
            return Fail("", "최상위 값이 객체가 아니다");
        }
        if (!ReadString(root, "jsonVersion", "", out.jsonVersion)) {
            return false;
        }
        const JsonValue* external = root.Find("externalLevels");
        if (external != nullptr && external->IsBool() && external->AsBool()) {
            return Fail("", "레벨을 따로 저장한 프로젝트(externalLevels)는 지원하지 않는다");
        }
        const JsonValue* worlds = root.Find("worlds");
        if (worlds != nullptr && worlds->IsArray() && !worlds->Items().empty()) {
            return Fail("", "여러 월드(worlds)는 지원하지 않는다");
        }
        const JsonValue* defs = Require(root, "defs", "");
        if (defs == nullptr) {
            return false;
        }
        if (!defs->IsObject()) {
            return Fail("", "defs 가 객체가 아니다");
        }
        const JsonValue* defList = ReadArray(*defs, "layers", "defs");
        if (defList == nullptr) {
            return false;
        }
        for (size_t i = 0; i < defList->Items().size(); ++i) {
            LayerDef def;
            if (!ReadLayerDef(defList->Items()[i], "defs.layers[" + std::to_string(i) + "]", def)) {
                return false;
            }
            out.layerDefs.push_back(std::move(def));
        }
        const JsonValue* levelList = ReadArray(root, "levels", "");
        if (levelList == nullptr) {
            return false;
        }
        for (size_t i = 0; i < levelList->Items().size(); ++i) {
            Level level;
            if (!ReadLevel(levelList->Items()[i], "levels[" + std::to_string(i) + "]", level)) {
                return false;
            }
            out.levels.push_back(std::move(level));
        }
        return true;
    }
};

}  // namespace

const Field* FindField(const std::vector<Field>& fields, std::string_view identifier) {
    for (const Field& field : fields) {
        if (field.identifier == identifier) {
            return &field;
        }
    }
    return nullptr;
}

const Layer* Level::FindLayer(std::string_view identifier) const {
    for (const Layer& layer : layers) {
        if (layer.identifier == identifier) {
            return &layer;
        }
    }
    return nullptr;
}

const LayerDef* Project::FindLayerDef(int uid) const {
    for (const LayerDef& def : layerDefs) {
        if (def.uid == uid) {
            return &def;
        }
    }
    return nullptr;
}

std::string_view Project::IntGridName(const Layer& layer, int value) const {
    if (value == 0) {
        return {};
    }
    const LayerDef* def = FindLayerDef(layer.defUid);
    if (def == nullptr) {
        return {};
    }
    for (const IntGridValue& entry : def->intGridValues) {
        if (entry.value == value) {
            return entry.identifier;
        }
    }
    return {};
}

bool ParseProject(std::string_view json, Project& out, std::string& error) {
    JsonValue root;
    if (!ParseJson(json, root, error)) {
        return false;
    }
    // 읽는 도중 실패해도 out 을 건드리지 않도록 임시 프로젝트에 읽고 끝에서 옮긴다
    Project project;
    Reader reader;
    if (!reader.ReadProject(root, project)) {
        error = reader.error;
        return false;
    }
    out = std::move(project);
    return true;
}

}  // namespace framework::ldtk
