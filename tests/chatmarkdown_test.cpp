// Chat markdown parser/layout checks. Run by tests/run.ps1.
#include <windows.h>

#include <cstdio>
#include <cwchar>
#include <string>

#include "chatmarkdown.hpp"

namespace {

int failures = 0;

void check(bool condition, const char *message) {
    if (!condition) {
        std::printf("FAIL: %s\n", message);
        ++failures;
    }
}

HFONT makeFont(int px, int weight, const wchar_t *face) {
    return CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, face);
}

}  // namespace

int main() {
    using namespace nc;

    const std::wstring markdown =
        L"# Heading\n\n"
        L"Hello **bold** and `code` and [link](https://example.com).\n\n"
        L"```cpp\nint main() { return 0; }\n```\n\n"
        L"- one\n"
        L"- two\n";

    const std::vector<ChatBlock> blocks = parseChatMarkdown(markdown);
    check(blocks.size() == 5, "expected heading + paragraph + code + two list items");
    if (blocks.size() == 5) {
        check(blocks[0].type == ChatBlock::Type::Heading && blocks[0].level == 1,
              "first block is an h1");
        check(blocks[1].type == ChatBlock::Type::Paragraph, "second block is a paragraph");
        check(blocks[2].type == ChatBlock::Type::Code && blocks[2].language == L"cpp",
              "third block is a cpp code fence");
        check(blocks[2].code.find(L"int main") != std::wstring::npos,
              "code fence content is preserved");
        check(blocks[3].type == ChatBlock::Type::Bullet &&
                  blocks[4].type == ChatBlock::Type::Bullet,
              "list items are bullets");
    }

    const std::wstring tableMarkdown =
        L"| Name | Value |\n"
        L"| --- | ---: |\n"
        L"| alpha | 1 |\n"
        L"| beta | 2 |\n";
    const std::vector<ChatBlock> tableBlocks = parseChatMarkdown(tableMarkdown);
    check(tableBlocks.size() == 1, "pipe table is one block");
    if (tableBlocks.size() == 1) {
        check(tableBlocks[0].type == ChatBlock::Type::Table, "pipe table type");
        check(tableBlocks[0].table.size() == 3, "pipe table header + two rows");
        if (tableBlocks[0].table.size() == 3) {
            check(tableBlocks[0].table[0][0] == L"Name" &&
                      tableBlocks[0].table[0][1] == L"Value",
                  "pipe table header cells");
            check(tableBlocks[0].table[2][0] == L"beta" &&
                      tableBlocks[0].table[2][1] == L"2",
                  "pipe table body cells");
        }
    }

    const std::vector<ChatInlineRun> runs =
        parseChatInline(L"a `b` **c** [d](https://example.com)");
    int codeRuns = 0;
    int boldRuns = 0;
    int linkRuns = 0;
    for (const ChatInlineRun &run : runs) {
        if (run.kind == ChatInlineRun::Kind::Code && run.text == L"b") ++codeRuns;
        if (run.kind == ChatInlineRun::Kind::Bold && run.text == L"c") ++boldRuns;
        if (run.kind == ChatInlineRun::Kind::Link && run.text == L"d") ++linkRuns;
    }
    check(codeRuns == 1, "inline code run");
    check(boldRuns == 1, "inline bold run");
    check(linkRuns == 1, "inline link run");

    // Table cells go through the same inline parser, so **bold** must become a
    // Bold run instead of literal asterisks in the painted cell.
    const std::vector<ChatInlineRun> tableRuns = parseChatInline(L"**bold** cell");
    check(tableRuns.size() >= 2 && tableRuns[0].kind == ChatInlineRun::Kind::Bold &&
              tableRuns[0].text == L"bold",
          "table cell bold run");

    HDC dc = CreateCompatibleDC(nullptr);
    check(dc != nullptr, "memory DC");
    if (!dc) return 1;

    ChatFontSet fonts;
    fonts.body = makeFont(13, FW_NORMAL, L"Segoe UI");
    fonts.bold = makeFont(13, FW_SEMIBOLD, L"Segoe UI");
    fonts.italic = makeFont(13, FW_NORMAL, L"Segoe UI");
    fonts.boldItalic = makeFont(13, FW_SEMIBOLD, L"Segoe UI");
    fonts.h1 = makeFont(20, FW_SEMIBOLD, L"Segoe UI");
    fonts.h2 = makeFont(16, FW_SEMIBOLD, L"Segoe UI");
    fonts.h3 = makeFont(14, FW_SEMIBOLD, L"Segoe UI");
    fonts.code = makeFont(12, FW_NORMAL, L"Consolas");
    fonts.small = makeFont(11, FW_NORMAL, L"Segoe UI");
    fonts.bodyLine = 20;
    fonts.codeLine = 18;
    fonts.bodySize = 13;
    fonts.smallSize = 11;
    fonts.h1Size = 20;
    fonts.h2Size = 16;
    fonts.h3Size = 14;
    fonts.spaceWidth = 4;

    ChatMarkdownStyle style;
    style.text = RGB(212, 212, 212);
    style.muted = RGB(156, 156, 156);
    style.link = RGB(77, 170, 252);
    style.codeText = RGB(215, 186, 125);
    style.codeBackground = RGB(30, 30, 30);
    style.codeBorder = RGB(58, 58, 58);
    style.blockBorder = RGB(69, 69, 69);
    style.quoteBackground = RGB(37, 37, 38);
    style.quoteBorder = RGB(69, 69, 69);
    style.toolbarBackground = RGB(30, 30, 30);
    style.toolbarForeground = RGB(204, 204, 204);
    style.toolbarBorder = RGB(58, 58, 58);
    for (int role = 0; role < static_cast<int>(TokenRole::Count); ++role) {
        style.token[role] = RGB(212, 212, 212);
    }

    ChatMarkdownResult measured =
        layoutChatMarkdown(dc, markdown, 300, fonts, style, 96, false, 0, 0);
    check(measured.height > 150, "markdown height includes all blocks");
    check(measured.naturalWidth > 0 && measured.naturalWidth <= 300,
          "natural width is clamped to the layout width");
    check(measured.codeBlocks.size() == 1, "one code block hit area");
    if (!measured.codeBlocks.empty()) {
        check(measured.codeBlocks[0].block.right <= 300, "code block fits the width");
        check(measured.codeBlocks[0].code.find(L"return 0") != std::wstring::npos,
              "code block text is copyable");
    }

    // CJK wrapping. A whitespace-delimited token model made the whole Chinese
    // sentence one "word", so the line only broke character by character after
    // a forced wrap: the chat showed "现在是 23" / "点多……" / "看看 NightCode" /
    // "的什么，". A browser breaks between any two wide characters instead, so
    // every line but a block's last must be filled.
    const std::wstring chatText =
        L"晚上好。\n\n现在是 23 点多……还在写代码吗？我在这儿，要看看 "
        L"NightCode 的什么，或者改点什么，说一声就好。";
    const int chatWidth = 240;
    const std::vector<ChatWrappedLine> wrapped =
        chatMarkdownLines(dc, chatText, chatWidth, fonts, style);
    for (const ChatWrappedLine &line : wrapped) {
        wchar_t buffer[512];
        swprintf(buffer, 512, L"  wrap [%3d] %ls\n", line.width, line.text.c_str());
        char utf8[2048]{};
        const int bytes = WideCharToMultiByte(CP_UTF8, 0, buffer, -1, utf8,
                                              static_cast<int>(sizeof(utf8)), nullptr, nullptr);
        if (bytes > 0) std::fputs(utf8, stdout);
    }
    check(wrapped.size() >= 3, "cjk paragraph wraps into several lines");
    const wchar_t *const closing = L"，。、；：！？）》」』”’";
    const int slack = 15;  // one 13 px CJK advance plus rounding
    size_t nightcodeLines = 0;
    for (size_t i = 0; i < wrapped.size(); ++i) {
        const ChatWrappedLine &line = wrapped[i];
        check(line.width <= chatWidth, "cjk line fits the layout width");
        if (!line.lastInBlock) {
            check(line.width + slack >= chatWidth,
                  "cjk line uses the available width (no premature break)");
        }
        if (!line.text.empty() && i > 0 && !wrapped[i - 1].lastInBlock) {
            check(wcschr(closing, line.text[0]) == nullptr,
                  "a line never starts with CJK closing punctuation");
        }
        if (line.text.find(L"NightCode") != std::wstring::npos) ++nightcodeLines;
    }
    check(nightcodeLines == 1, "a latin word is never split across lines");

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = 320;
    info.bmiHeader.biHeight = -700;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    check(bitmap != nullptr, "DIB for paint");
    if (bitmap) {
        HGDIOBJ old = SelectObject(dc, bitmap);
        ChatMarkdownResult painted =
            layoutChatMarkdown(dc, markdown, 300, fonts, style, 96, true, 10, 10, 0);
        check(painted.height == measured.height, "paint and measure agree on height");
        SelectObject(dc, old);
        DeleteObject(bitmap);
    }

    for (HFONT font : {fonts.body, fonts.bold, fonts.italic, fonts.boldItalic, fonts.h1,
                       fonts.h2, fonts.h3, fonts.code, fonts.small}) {
        if (font) DeleteObject(font);
    }
    DeleteDC(dc);

    if (failures == 0) std::printf("chatmarkdown_test: ok\n");
    return failures == 0 ? 0 : 1;
}
