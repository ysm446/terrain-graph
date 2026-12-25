#pragma once

#include "building/Graph.h"

#include <utility>
#include <vector>

// ノード定義のパラメータを書くための小さな関数（建物グラフと樹木グラフで共有する）。
namespace tg::building {

inline ParamDef FloatParam(const char* name, const char* label, float value, float minValue, float maxValue,
                           const char* tooltip = "") {
    ParamValue v;
    v.f = value;
    return ParamDef{name, label, ParamType::Float, v, minValue, maxValue, {}, tooltip};
}

inline ParamDef IntParam(const char* name, const char* label, int value, int minValue, int maxValue, const char* tooltip = "") {
    ParamValue v;
    v.i = value;
    return ParamDef{name, label, ParamType::Int, v, static_cast<float>(minValue), static_cast<float>(maxValue), {}, tooltip};
}

inline ParamDef EnumParam(const char* name, const char* label, int value, std::vector<const char*> items,
                          const char* tooltip = "") {
    ParamValue v;
    v.i = value;
    return ParamDef{name, label, ParamType::Enum, v, 0.0f, 0.0f, std::move(items), tooltip};
}

inline ParamDef TextParam(const char* name, const char* label, const char* value, const char* tooltip = "") {
    ParamValue v;
    v.text = value;
    return ParamDef{name, label, ParamType::Text, v, 0.0f, 0.0f, {}, tooltip};
}

}  // namespace tg::building
