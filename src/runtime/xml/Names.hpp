// SPDX-License-Identifier: GPL-3.0-or-later
// What the client itself names in an interface file: its types of widgets with the one each is made from, and the
// attributes and elements its loader asks a node for. The 32-bit and the 64-bit client read the same ones.

#pragma once

#include <cstdint>

namespace wxl::runtime::xml::names
{
    /// Whether the type `type` is `base` or made from it: 1 yes, 0 no, -1 when one of the two is no type the client
    /// names. The case is ignored, as IsObjectType does.
    int TypeIs(const char* type, const char* base);

    /// Whether the client's loader reads an attribute (WXL_XML_ATTRIBUTE) or an element (WXL_XML_BLOCK) of this name,
    /// whatever the class.
    int ClientReads(uint32_t kind, const char* name);
}
