// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "catalog/descriptiontext.h"

#include <cstring>
#include <utility>

namespace store {

// AppStream's description is XML markup. What an application's page needs
// is the text: tags dropped, entities resolved, paragraphs kept as blank
// lines, lists as lines with a leading dash.
std::string descriptionText(const char* markup)
{
    if (!markup || !*markup)
        return {};
    std::string text = markup;
    // Paragraph and line breaks become newlines; every other tag goes. The
    // empty replacements are empty C strings, never null: the 0.1.1 table
    // held null `const char*` values for these four tags, and replace()
    // measures the replacement with strlen -- on a catalog whose
    // descriptions carry <em> or <code> (a stock Debian desktop's does),
    // the worker thread that reads the catalog died at the first one, which
    // is what SIGSEGV at titanium-store+0x8d58a was.
    static const std::pair<const char*, const char*> kBlocks[] = {
        {"<p>", "\n"}, {"</p>", "\n\n"}, {"<li>", "- "}, {"</li>", "\n"},
        {"<ul>", "\n"}, {"</ul>", "\n"}, {"<ol>", "\n"}, {"</ol>", "\n"},
        {"<em>", ""}, {"</em>", ""}, {"<code>", ""}, {"</code>", ""},
    };
    for (const auto& [tag, replacement] : kBlocks) {
        size_t at = 0;
        while ((at = text.find(tag, at)) != std::string::npos)
            text.replace(at, strlen(tag), replacement);
    }
    // Any tag left over.
    bool inTag = false;
    std::string stripped;
    stripped.reserve(text.size());
    for (const char c : text) {
        if (c == '<')
            inTag = true;
        else if (c == '>')
            inTag = false;
        else if (!inTag)
            stripped.push_back(c);
    }
    // The entities AppStream's own pages use.
    size_t at = 0;
    while ((at = stripped.find('&', at)) != std::string::npos) {
        const size_t end = stripped.find(';', at);
        if (end == std::string::npos)
            break;
        const std::string entity = stripped.substr(at + 1, end - at - 1);
        std::string value;
        if (entity == "amp")
            value = "&";
        else if (entity == "lt")
            value = "<";
        else if (entity == "gt")
            value = ">";
        else if (entity == "quot")
            value = "\"";
        else if (entity == "apos")
            value = "'";
        if (value.empty()) {
            at = end + 1;
            continue;
        }
        stripped.replace(at, end - at + 1, value);
        at += value.size();
    }
    // Three or more newlines become two; trailing spaces off the lines.
    std::string result;
    result.reserve(stripped.size());
    int newlines = 0;
    for (const char c : stripped) {
        if (c == '\n') {
            while (!result.empty() && result.back() == ' ')
                result.pop_back();
            if (++newlines <= 2)
                result.push_back('\n');
        } else {
            newlines = 0;
            result.push_back(c);
        }
    }
    while (!result.empty() && (result.back() == '\n' || result.back() == ' '))
        result.pop_back();
    while (!result.empty() && result.front() == '\n')
        result.erase(result.begin());
    return result;
}

} // namespace store
