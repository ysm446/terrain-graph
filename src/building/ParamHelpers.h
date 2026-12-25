#pragma once

#include "building/Graph.h"

#include <utility>
#include <vector>

// ノード定義のパラメータを書くための小さな関数。
namespace tg::building {

inline ParamDef FloatParam(const char* name, ui::LocalizedText label, float value, float minValue, float maxValue,
                           ui::LocalizedText tooltip = {"", ""}) {
    ParamValue v;
    v.f = value;
    return ParamDef{name, label, ParamType::Float, v, minValue, maxValue, {}, tooltip};
}

inline ParamDef IntParam(const char* name, ui::LocalizedText label, int value, int minValue, int maxValue, ui::LocalizedText tooltip = {"", ""}) {
    ParamValue v;
    v.i = value;
    return ParamDef{name, label, ParamType::Int, v, static_cast<float>(minValue), static_cast<float>(maxValue), {}, tooltip};
}

inline ParamDef EnumParam(const char* name, ui::LocalizedText label, int value, std::vector<ui::LocalizedText> items,
                          ui::LocalizedText tooltip = {"", ""}) {
    ParamValue v;
    v.i = value;
    return ParamDef{name, label, ParamType::Enum, v, 0.0f, 0.0f, std::move(items), tooltip};
}

inline ParamDef TextParam(const char* name, ui::LocalizedText label, const char* value, ui::LocalizedText tooltip = {"", ""}) {
    ParamValue v;
    v.text = value;
    return ParamDef{name, label, ParamType::Text, v, 0.0f, 0.0f, {}, tooltip};
}

}  // namespace tg::building
