#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "Loom/Json.h"

// LDtk(https://ldtk.io) 프로젝트 파일(.ldtk, JSON) 읽기. 게임이 쓰는 것만 읽는다: 레이어 정의(IntGrid 값 이름), 레벨(이름·크기·월드 위치·필드),
// 레이어 인스턴스(IntGrid 칸 값, 엔티티와 필드). 타일·자동 레이어의 타일, 타일셋, 엔티티 정의의 그림은 읽지 않는다.
// 무엇을 어떤 레이어·엔티티·필드 이름으로 둘지와 그 뜻은 게임이 정한다
namespace framework::ldtk {

enum class LayerType : unsigned char { IntGrid, Entities, Tiles, AutoLayer };

// IntGrid 레이어 정의의 값 하나. 칸 값 0 은 빈칸이라 정의가 없다
struct IntGridValue {
    int value = 0;
    std::string identifier;
};

// defs.layers 의 레이어 정의
struct LayerDef {
    int uid = 0;
    std::string identifier;
    LayerType type = LayerType::IntGrid;
    int gridSize = 0;
    std::vector<IntGridValue> intGridValues;
};

// 레벨·엔티티의 필드 인스턴스(__identifier, __type, __value). 값이 없는 필드는 value 가 null 이다.
// type 은 LDtk 표기 그대로다("Int", "String", "LocalEnum.이름", "Array<Int>" 등)
struct Field {
    std::string identifier;
    std::string type;
    loom::JsonValue value;
};

// fields 에서 identifier 가 같은 첫 필드. 없으면 nullptr
const Field* FindField(const std::vector<Field>& fields, std::string_view identifier);

// 엔티티 인스턴스. px 는 레벨 왼쪽 위 기준의 기준점(pivot) 픽셀 위치이고, 사각형 왼쪽 위는 px - pivot × 크기다.
// grid 는 LDtk 의 __grid 그대로다: 기준점이 든 칸이되, 기준점이 오른쪽·아래 끝(pivot 1)인 축은 1 픽셀 안쪽 칸이다
struct Entity {
    std::string identifier;
    std::string iid;
    int pxX = 0;
    int pxY = 0;
    float pivotX = 0.0f;
    float pivotY = 0.0f;
    int width = 0;
    int height = 0;
    int gridX = 0;
    int gridY = 0;
    std::vector<Field> fields;
};

// 레벨의 레이어 인스턴스. intGrid 는 IntGrid 레이어만, 행 우선 cellWidth × cellHeight 칸이다. entities 는 Entities 레이어만 채운다
struct Layer {
    std::string identifier;
    LayerType type = LayerType::IntGrid;
    int defUid = 0;
    int gridSize = 0;
    int cellWidth = 0;
    int cellHeight = 0;
    std::vector<int> intGrid;
    std::vector<Entity> entities;
};

struct Level {
    std::string identifier;
    std::string iid;
    int worldX = 0;
    int worldY = 0;
    int pxWidth = 0;
    int pxHeight = 0;
    std::vector<Field> fields;
    std::vector<Layer> layers;  // 파일 순서(LDtk 는 위에 그리는 레이어가 앞이다)

    // identifier 가 같은 첫 레이어. 없으면 nullptr
    const Layer* FindLayer(std::string_view identifier) const;
};

struct Project {
    std::string jsonVersion;
    std::vector<LayerDef> layerDefs;
    std::vector<Level> levels;  // 파일 순서

    // uid 가 같은 레이어 정의. 없으면 nullptr
    const LayerDef* FindLayerDef(int uid) const;
    // layer 의 칸 값 value 에 붙은 IntGrid 값 이름. 0 이거나 정의에 없으면 빈 문자열
    std::string_view IntGridName(const Layer& layer, int value) const;
};

// .ldtk 프로젝트 JSON 을 읽는다. 레벨을 따로 저장한 프로젝트(externalLevels), 여러 월드(worlds 가 비지 않음), 오프셋이 있는 레이어
// (__pxTotalOffsetX/Y 가 0 이 아님)는 실패한다. 읽는 필드가 없거나 종류가 다르면 실패하고, IntGrid 칸 수가 cellWidth × cellHeight 와
// 다르면 실패한다. 실패하면 error 에 JSON 오류("줄:칸: 까닭")나 "levels[2].layerInstances[0]: 까닭" 꼴의 위치와 까닭을 넣고 out 은 그대로 둔다
bool ParseProject(std::string_view json, Project& out, std::string& error);

}  // namespace framework::ldtk
