// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime/xml/Names.hpp"

#include "wxl/abi/Xml.h"

#include <cstring>

namespace wxl::runtime::xml::names
{
    namespace
    {
        /// The types the client names and the one each is made from, as their IsA(name) answer.
        struct TypeName
        {
            const char* name;
            const char* base;
        };
        constexpr TypeName kTypes[] = {
            { "Object", nullptr },          { "Region", "Object" },         { "Frame", "Region" },
            { "Texture", "Region" },        { "FontString", "Region" },     { "Button", "Frame" },
            { "CheckButton", "Button" },    { "ColorSelect", "Frame" },     { "EditBox", "Frame" },
            { "SimpleHTML", "Frame" },      { "MessageFrame", "Frame" },    { "ScrollingMessageFrame", "Frame" },
            { "Model", "Frame" },           { "MovieFrame", "Frame" },      { "ScrollFrame", "Frame" },
            { "Slider", "Frame" },          { "StatusBar", "Frame" },       { "Cooldown", "Frame" },
            { "Minimap", "Frame" },         { "QuestPOIFrame", "Frame" },   { "GameTooltip", "Frame" },
            { "PlayerModel", "Model" },     { "DressUpModel", "PlayerModel" }, { "TabardModel", "PlayerModel" },
            { "AnimationGroup", "Object" }, { "Animation", "Object" },      { "Alpha", "Animation" },
            { "Path", "Animation" },        { "Rotation", "Animation" },    { "Scale", "Animation" },
            { "Translation", "Animation" }, { "ControlPoint", "Object" },   { "Font", "Object" },
        };

        const TypeName* FindType(const char* name)
        {
            for (const TypeName& type : kTypes)
                if (_stricmp(type.name, name) == 0) return &type;
            return nullptr;
        }

        /// The attributes and the elements the client's loader asks a node for by name, whatever the class.
        constexpr const char* kClientAttributes[] = {
            "LLx", "LLy", "LRx", "LRy", "ULx", "ULy", "URx", "URy", "a", "action", "align", "alpha", "alphaMode", "angle",
            "autoFocus", "axis", "axisX", "axisY", "b", "bgFile", "blinkSpeed", "bordertexture", "bottom", "buttonLeft",
            "buttonRight", "bytes", "change", "checked", "clampedToScreen", "countInvisibleLetters", "curve", "debug", "default",
            "defaultValue", "degrees", "depth", "displayDuration", "dontSavePosition", "drawEdge", "drawLayer", "duration",
            "edgeFile", "enableKeyboard", "enableMouse", "enabled", "endDelay", "fade", "fadeDuration", "file", "filltexture",
            "fogFar", "fogNear", "font", "frameLevel", "frameStrata", "function", "g", "glow", "header", "height", "hidden",
            "historyLines", "horizTile", "href", "hyperlinkFormat", "id", "ignoreArrows", "indented", "index", "inherits",
            "initialOffsetX", "initialOffsetY", "insertMode", "joystick", "justifyH", "justifyV", "left", "letters", "level",
            "looping", "maxFramerate", "maxLines", "maxValue", "minValue", "minimapPlayerTexture", "monochrome",
            "motionScriptsWhileDisabled", "movable", "multiLine", "name", "nonBlocking", "nonspacewrap", "numeric", "offsetX",
            "offsetY", "order", "orientation", "outline", "parent", "parentKey", "password", "platform", "point", "pressure",
            "protected", "r", "radians", "registerForClicks", "relativePoint", "relativeTo", "resizable", "reverse", "right",
            "rotatesTexture", "runOnUp", "scale", "scaleX", "scaleY", "setAllPoints", "smoothing", "spacing", "speedScale", "src",
            "startDelay", "stickIndex", "style", "text", "tile", "top", "toplevel", "type", "val", "value", "valueStep", "version",
            "vertTile", "virtual", "width", "wordwrap", "x", "y",
        };
        constexpr const char* kClientElements[] = {
            "AbsDimension", "AbsInset", "AbsValue", "Alpha", "Anchors", "Animation", "AnimationGroup", "Animations", "Attribute",
            "Attributes", "Backdrop", "BackgroundInsets", "BarColor", "BarTexture", "BorderColor", "ButtonText", "CheckedTexture",
            "Color", "ColorValueTexture", "ColorValueThumbTexture", "ColorWheelTexture", "ColorWheelThumbTexture", "ControlPoint",
            "ControlPoints", "DisabledCheckedTexture", "DisabledColor", "DisabledFont", "DisabledTexture", "EdgeSize", "FogColor",
            "FontHeight", "FontString", "FontStringHeader1", "FontStringHeader2", "FontStringHeader3", "Frames", "Gradient",
            "HighlightColor", "HighlightFont", "HighlightTexture", "HitRectInsets", "Layer", "Layers", "MaxColor", "MinColor",
            "NormalColor", "NormalFont", "NormalTexture", "Offset", "Origin", "Path", "PushedTextOffset", "PushedTexture", "Rect",
            "RelDimension", "RelInset", "RelValue", "ResizeBounds", "Rotation", "Scale", "Scripts", "ScrollChild", "Shadow", "Size",
            "TexCoords", "TextInsets", "Texture", "ThumbTexture", "TileSize", "TitleRegion", "Translation", "maxResize", "minResize",
        };
    }

    int TypeIs(const char* type, const char* base)
    {
        const TypeName* at = FindType(type);
        if (!at || !FindType(base)) return -1;
        for (; at; at = at->base ? FindType(at->base) : nullptr)
            if (_stricmp(at->name, base) == 0) return 1;
        return 0;
    }

    int ClientReads(uint32_t kind, const char* name)
    {
        if (kind == WXL_XML_ATTRIBUTE)
        {
            for (const char* known : kClientAttributes)
                if (_stricmp(known, name) == 0) return 1;
            return 0;
        }
        for (const char* known : kClientElements)
            if (_stricmp(known, name) == 0) return 1;
        return 0;
    }
}
