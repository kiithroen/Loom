#include "Framework/Ldtk.h"

#include <limits>
#include <utility>

namespace framework::ldtk {

namespace {

using loom::JsonValue;

// 공용 리더에 LDtk 전용 읽기를 더한다. 실패하면 Error() 에 "경로: 까닭"을 남기고 false 를 돌려준다
struct Reader : loom::JsonReader {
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
        const double dx = v->Items()[0].AsNumber();
        const double dy = v->Items()[1].AsNumber();
        const double maxF = static_cast<double>(std::numeric_limits<float>::max());
        if (dx < -maxF || dx > maxF || dy < -maxF || dy > maxF) {
            return Fail(path, std::string(key) + " 가 float 범위를 넘는다");
        }
        x = static_cast<float>(dx);
        y = static_cast<float>(dy);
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
        const JsonValue* list = RequireArray(obj, "fieldInstances", path);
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
        if (out.gridSize <= 0) {
            return Fail(path, "gridSize 는 1 이상이어야 한다");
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

    bool ReadTilesetDef(const JsonValue& obj, const std::string& path, TilesetDef& out) {
        if (!obj.IsObject()) {
            return Fail(path, "객체가 아니다");
        }
        if (!ReadInt(obj, "uid", path, out.uid) || !ReadString(obj, "identifier", path, out.identifier) ||
            !ReadInt(obj, "pxWid", path, out.pxWidth) || !ReadInt(obj, "pxHei", path, out.pxHeight) ||
            !ReadInt(obj, "tileGridSize", path, out.gridSize) || !ReadInt(obj, "spacing", path, out.spacing) ||
            !ReadInt(obj, "padding", path, out.padding)) {
            return false;
        }
        if (out.pxWidth < 0 || out.pxHeight < 0 || out.gridSize <= 0 || out.spacing < 0 || out.padding < 0) {
            return Fail(path, "타일셋 크기·간격은 0 이상, tileGridSize 는 1 이상이어야 한다");
        }
        const JsonValue* rel = Require(obj, "relPath", path);
        if (rel == nullptr) {
            return false;
        }
        if (rel->IsString()) {
            out.relPath = rel->AsString();
        } else if (!rel->IsNull()) {
            return Fail(path, "relPath 가 문자열이 아니다");
        }
        return true;
    }

    // key 의 타일 배열(gridTiles·autoLayerTiles)을 out 뒤에 붙인다. 키가 없으면 타일이 없는 것이다
    bool ReadTiles(const JsonValue& obj, const char* key, const std::string& path, std::vector<TileInstance>& out) {
        const JsonValue* list = obj.Find(key);
        if (list == nullptr) {
            return true;
        }
        if (!list->IsArray()) {
            return Fail(path, std::string(key) + " 가 배열이 아니다");
        }
        out.reserve(list->Items().size());
        for (size_t i = 0; i < list->Items().size(); ++i) {
            const JsonValue& item = list->Items()[i];
            const std::string where = path + "." + key + "[" + std::to_string(i) + "]";
            if (!item.IsObject()) {
                return Fail(where, "객체가 아니다");
            }
            TileInstance tile;
            int flip = 0;
            if (!ReadIntPair(item, "px", where, tile.pxX, tile.pxY) || !ReadIntPair(item, "src", where, tile.srcX, tile.srcY) ||
                !ReadInt(item, "f", where, flip) || !ReadInt(item, "t", where, tile.id)) {
                return false;
            }
            if (flip < 0 || flip > 3) {
                return Fail(where, "f(뒤집기 비트)가 0 ~ 3 이 아니다");
            }
            if (tile.srcX < 0 || tile.srcY < 0 || tile.id < 0) {
                return Fail(where, "타일 src 와 t 는 0 이상이어야 한다");
            }
            tile.flipX = (flip & 1) != 0;
            tile.flipY = (flip & 2) != 0;
            out.push_back(tile);
        }
        return true;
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
        if (out.gridSize <= 0 || out.cellWidth < 0 || out.cellHeight < 0) {
            return Fail(path, "__gridSize 는 1 이상, __cWid/__cHei 는 0 이상이어야 한다");
        }
        if (offsetX != 0 || offsetY != 0) {
            return Fail(path, "레이어 오프셋은 지원하지 않는다");
        }
        if (const JsonValue* tileset = obj.Find("__tilesetDefUid"); tileset != nullptr && !tileset->IsNull()) {
            if (!tileset->GetInt(out.tilesetDefUid) || out.tilesetDefUid < 0) {
                return Fail(path, "__tilesetDefUid 가 0 이상 정수가 아니다");
            }
        }
        if (out.type != LayerType::Entities &&
            !ReadTiles(obj, out.type == LayerType::Tiles ? "gridTiles" : "autoLayerTiles", path, out.tiles)) {
            return false;
        }
        if (!out.tiles.empty() && out.tilesetDefUid < 0) {
            return Fail(path, "타일셋(__tilesetDefUid) 없이 타일이 있다");
        }
        if (out.type == LayerType::IntGrid) {
            const JsonValue* csv = RequireArray(obj, "intGridCsv", path);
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
            const JsonValue* list = RequireArray(obj, "entityInstances", path);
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
        if (external != nullptr && !external->IsNull()) {
            if (!external->IsBool()) {
                return Fail("", "externalLevels 가 불리언이 아니다");
            }
            if (external->AsBool()) {
                return Fail("", "레벨을 따로 저장한 프로젝트(externalLevels)는 지원하지 않는다");
            }
        }
        const JsonValue* worlds = root.Find("worlds");
        if (worlds != nullptr && !worlds->IsNull()) {
            if (!worlds->IsArray()) {
                return Fail("", "worlds 가 배열이 아니다");
            }
            if (!worlds->Items().empty()) {
                return Fail("", "여러 월드(worlds)는 지원하지 않는다");
            }
        }
        const JsonValue* defs = Require(root, "defs", "");
        if (defs == nullptr) {
            return false;
        }
        if (!defs->IsObject()) {
            return Fail("", "defs 가 객체가 아니다");
        }
        const JsonValue* defList = RequireArray(*defs, "layers", "defs");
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
        if (const JsonValue* tilesets = defs->Find("tilesets"); tilesets != nullptr && !tilesets->IsNull()) {
            if (!tilesets->IsArray()) {
                return Fail("defs", "tilesets 가 배열이 아니다");
            }
            for (size_t i = 0; i < tilesets->Items().size(); ++i) {
                TilesetDef def;
                if (!ReadTilesetDef(tilesets->Items()[i], "defs.tilesets[" + std::to_string(i) + "]", def)) {
                    return false;
                }
                out.tilesetDefs.push_back(std::move(def));
            }
        }
        const JsonValue* levelList = RequireArray(root, "levels", "");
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
        for (size_t li = 0; li < out.levels.size(); ++li) {
            const std::vector<Layer>& layers = out.levels[li].layers;
            for (size_t i = 0; i < layers.size(); ++i) {
                if (layers[i].tilesetDefUid >= 0 && out.FindTilesetDef(layers[i].tilesetDefUid) == nullptr) {
                    return Fail("levels[" + std::to_string(li) + "].layerInstances[" + std::to_string(i) + "]",
                                "타일셋 " + std::to_string(layers[i].tilesetDefUid) + " 이 defs.tilesets 에 없다");
                }
            }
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

const Layer* Level::FindLayer(std::string_view name) const {
    for (const Layer& layer : layers) {
        if (layer.identifier == name) {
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

const TilesetDef* Project::FindTilesetDef(int uid) const {
    for (const TilesetDef& def : tilesetDefs) {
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
    if (!loom::ParseJson(json, root, error)) {
        return false;
    }
    // 읽는 도중 실패해도 out 을 건드리지 않도록 임시 프로젝트에 읽고 끝에서 옮긴다
    Project project;
    Reader reader;
    if (!reader.ReadProject(root, project)) {
        error = reader.Error();
        return false;
    }
    out = std::move(project);
    return true;
}

}  // namespace framework::ldtk
