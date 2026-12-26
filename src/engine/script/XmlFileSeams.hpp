// SPDX-License-Identifier: GPL-3.0-or-later
// The client's side of the files of wxl.xml: the changes of a parsed tree, and what tells each interface file and each
// script file to the registry (runtime/xml/Files.hpp).

#pragma once

#include <cstddef>

namespace wxl::script::xmlfiles
{
    // The members of runtime/xml/Xml.hpp's Host, on nodes the registry checked.
    int   NodeSetName(void* node, const char* name);
    int   NodeSetText(void* node, const char* text);
    int   NodeSetAttribute(void* node, const char* name, const char* value);
    void* NodeAdd(void* parent, void* before, const char* name);
    void* NodeCopy(void* node, void* parent, void* before);
    int   NodeMove(void* node, void* parent, void* before);
    int   NodeRemove(void* node);
    void  NodeFree(void* node);

    /// The first function is given: the loader's functions are hooked then, never before. False when one refuses. When the
    /// last function is gone the hooks stay and tell nothing.
    bool ListenFiles(bool heard);
    bool ListenSources(bool heard);
}
