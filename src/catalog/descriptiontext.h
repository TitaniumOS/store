// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>

namespace store {

// AppStream's description markup reduced to the text an application's page
// shows: tags dropped, entities resolved, paragraphs kept as blank lines,
// lists as lines with a leading dash. Null and empty markup answer empty.
//
// Pure text conversion, independent of the AppStream library, so the
// conversion the catalog's worker thread runs on every component is tested
// on its own.
std::string descriptionText(const char* markup);

} // namespace store
