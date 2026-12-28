// SPDX-License-Identifier: GPL-3.0-or-later
// The outfit an extension gives a model, as the client takes it: for a frame (ScriptBridge.cpp) and for a stage (StagesBridge.cpp).

#pragma once

#include "host/ClientTables.hpp"
#include "wxl/abi/Script.h"

#include <algorithm>
#include <cstddef>

namespace wxl::host
{
    /// Reads `outfit`, which is the extension's; false when it is shorter than the first version.
    inline bool ReadOutfit(const WXL_ModelOutfit& outfit, ext_model_outfit& given)
    {
        if (outfit.structSize < offsetof(WXL_ModelOutfit, items) + sizeof outfit.items) return false;
        given = {
            sizeof(ext_model_outfit), outfit.display, outfit.race, outfit.sex, outfit.classId, outfit.skin,
            outfit.face, outfit.hairStyle, outfit.hairColour, outfit.facialHair, {},
        };
        std::copy_n(outfit.items, WXL_OUTFIT_ITEMS, given.items);
        return true;
    }
}
