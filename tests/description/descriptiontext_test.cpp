// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "catalog/descriptiontext.h"

#include <gtest/gtest.h>

using namespace store;

// The regression of the launch crash of 0.1.1: the tag table's empty
// replacements were null `const char*` values, so the first description a
// populated catalog carried with <em> or <code> in it killed the worker
// thread that read the catalog, inside strlen() under std::string::replace.
// Every markup the real catalogs carry must convert to text, not crash.
TEST(DescriptionTextTest, EmphasisAndCodeTagsAreDropped)
{
    EXPECT_EQ(descriptionText("<p>Use <em>apt</em> to install.</p>"),
              "Use apt to install.");
    EXPECT_EQ(descriptionText("<p>Run <code>apt update</code> first.</p>"),
              "Run apt update first.");
    EXPECT_EQ(descriptionText("<p><em>Everything</em> <code>emphasised</code>.</p>"),
              "Everything emphasised.");
    // The tags with nothing between them, the closing tag alone, and the
    // tags in immediate succession -- all were null replacements in 0.1.1.
    EXPECT_EQ(descriptionText("<em></em>"), "");
    EXPECT_EQ(descriptionText("</code><em>"), "");
    EXPECT_EQ(descriptionText("<p>A<code>b</code><em>c</em></p>"), "Abc");
}

// A stock Debian desktop's catalog carries descriptions like this one; the
// crash reproduced at the first such component the worker thread reached.
TEST(DescriptionTextTest, RealisticDebianDescriptionConverts)
{
    const char* markup =
        "<p>Vim is an <em>almost</em> compatible version of the UNIX editor "
        "<code>vi</code>.</p>"
        "<p>Many small commands can be run with <code>:</code> keys:</p>"
        "<ul><li><code>:q</code> to quit</li><li><code>:w</code> to write</li></ul>";
    const std::string text = descriptionText(markup);
    EXPECT_NE(text.find("almost compatible"), std::string::npos);
    EXPECT_NE(text.find("UNIX editor vi."), std::string::npos);
    EXPECT_NE(text.find("- :q to quit"), std::string::npos);
    // What never survives: the tags themselves.
    EXPECT_EQ(text.find('<'), std::string::npos);
    EXPECT_EQ(text.find('>'), std::string::npos);
}

// Missing, empty and blank markup answer empty, never null.
TEST(DescriptionTextTest, MissingAndEmptyMarkupAnswerEmpty)
{
    EXPECT_EQ(descriptionText(nullptr), "");
    EXPECT_EQ(descriptionText(""), "");
    EXPECT_EQ(descriptionText("<p></p>"), "");
    EXPECT_EQ(descriptionText("   <p>  </p>  "), "");
}

// Paragraphs become blank lines, lists become dashed lines.
TEST(DescriptionTextTest, ParagraphsAndListsLayOut)
{
    EXPECT_EQ(descriptionText("<p>One</p><p>Two</p>"), "One\n\nTwo");
    EXPECT_EQ(descriptionText("<ul><li>First</li><li>Second</li></ul>"),
              "- First\n- Second");
    EXPECT_EQ(descriptionText("<ol><li>Only</li></ol>"), "- Only");
}

// The entities AppStream's own pages use resolve; what is not an entity
// stays as it was, and an ampersand with no semicolon after it ends the
// search without eating anything.
TEST(DescriptionTextTest, EntitiesResolveAndUnknownOnesStay)
{
    EXPECT_EQ(descriptionText("<p>a &amp; b</p>"), "a & b");
    EXPECT_EQ(descriptionText("<p>&lt;tag&gt;</p>"), "<tag>");
    EXPECT_EQ(descriptionText("<p>&quot;q&quot; &apos;a&apos;</p>"), "\"q\" 'a'");
    // Not entities the conversion knows: kept verbatim, semicolon and all.
    EXPECT_EQ(descriptionText("<p>A &mdash; B</p>"), "A &mdash; B");
    EXPECT_EQ(descriptionText("<p>1 &lt 2</p>"), "1 &lt 2");
    EXPECT_EQ(descriptionText("<p>Ends with &</p>"), "Ends with &");
}

// Unknown tags and attributes go away entirely: the table's exact matches
// become their replacements first, and anything left is stripped from '<'
// to '>' -- attributes included.
TEST(DescriptionTextTest, UnknownTagsAreStripped)
{
    // The attributed opening tag matches no table entry, so it is stripped
    // whole; the plain closing tag still breaks the line.
    EXPECT_EQ(descriptionText("<p>a <ul type=\"disc\">b</ul> c</p>"), "a b\n c");
    EXPECT_EQ(descriptionText("<p>before <custom>inside</custom> after</p>"),
              "before inside after");
    EXPECT_EQ(descriptionText("<p>unclosed <b>bold"), "unclosed bold");
}

// Whitespace the markup leaves behind is tidied: three or more newlines
// become two, trailing spaces leave the ends of lines, and nothing but
// newlines and spaces surrounds the result.
TEST(DescriptionTextTest, ExcessWhitespaceCollapses)
{
    EXPECT_EQ(descriptionText("<p>One</p><p></p><p></p><p>Two</p>"), "One\n\nTwo");
    EXPECT_EQ(descriptionText("<p>Trailing spaces   </p><p>go</p>"),
              "Trailing spaces\n\ngo");
    EXPECT_EQ(descriptionText("\n\n<p>Wrapped</p>\n\n"), "Wrapped");
}
