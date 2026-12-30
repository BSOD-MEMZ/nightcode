#include "chatmarkdown.hpp"

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <map>
#include <shlwapi.h>
#include <utility>
#include <wincodec.h>

#include "i18n.hpp"

namespace nc {
namespace {

bool startsWith(const std::wstring &s, const wchar_t *prefix) {
    const size_t n = wcslen(prefix);
    return s.size() >= n && s.compare(0, n, prefix) == 0;
}

std::wstring replaceAll(std::wstring text, const std::wstring &from,
                        const std::wstring &to) {
    if (from.empty()) return text;
    size_t position = 0;
    while ((position = text.find(from, position)) != std::wstring::npos) {
        text.replace(position, from.size(), to);
        position += to.size();
    }
    return text;
}

std::wstring latexToUnicode(std::wstring text) {
    static const std::pair<const wchar_t *, const wchar_t *> replacements[] = {
        {L"\\alpha", L"α"},   {L"\\beta", L"β"},    {L"\\gamma", L"γ"},
        {L"\\delta", L"δ"},   {L"\\Delta", L"Δ"},   {L"\\epsilon", L"ε"},
        {L"\\theta", L"θ"},   {L"\\lambda", L"λ"},  {L"\\mu", L"μ"},
        {L"\\pi", L"π"},      {L"\\rho", L"ρ"},     {L"\\sigma", L"σ"},
        {L"\\tau", L"τ"},     {L"\\phi", L"φ"},     {L"\\omega", L"ω"},
        {L"\\Omega", L"Ω"},   {L"\\sum", L"∑"},     {L"\\prod", L"∏"},
        {L"\\int", L"∫"},     {L"\\infty", L"∞"},   {L"\\sqrt", L"√"},
        {L"\\times", L"×"},   {L"\\cdot", L"·"},    {L"\\pm", L"±"},
        {L"\\le", L"≤"},      {L"\\leq", L"≤"},     {L"\\ge", L"≥"},
        {L"\\geq", L"≥"},     {L"\\ne", L"≠"},      {L"\\neq", L"≠"},
        {L"\\approx", L"≈"},  {L"\\rightarrow", L"→"}, {L"\\leftarrow", L"←"},
        {L"\\Rightarrow", L"⇒"}, {L"\\to", L"→"},
    };
    for (const auto &[from, to] : replacements) text = replaceAll(text, from, to);
    std::wstring out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'\\' && i + 2 < text.size()) {
            // \frac{a}{b} -> (a)/(b) is enough for a native preview; full TeX is
            // deliberately out of scope.
            ++i;
            out.push_back(text[i]);
            continue;
        }
        if (text[i] == L'^' && i + 1 < text.size()) {
            const wchar_t c = text[i + 1];
            const wchar_t *sup = nullptr;
            switch (c) {
                case L'0': sup = L"⁰"; break;
                case L'1': sup = L"¹"; break;
                case L'2': sup = L"²"; break;
                case L'3': sup = L"³"; break;
                case L'n': sup = L"ⁿ"; break;
                default: break;
            }
            if (sup) {
                out += sup;
                ++i;
                continue;
            }
        }
        out.push_back(text[i]);
    }
    out = replaceAll(out, L"{", L"");
    out = replaceAll(out, L"}", L"");
    return out;
}

std::wstring trim(const std::wstring &s) {
    size_t first = 0;
    while (first < s.size() && iswspace(s[first])) ++first;
    size_t last = s.size();
    while (last > first && iswspace(s[last - 1])) --last;
    return s.substr(first, last - first);
}

std::vector<std::wstring> splitLines(const std::wstring &text) {
    std::vector<std::wstring> lines;
    std::wstring current;
    for (wchar_t c : text) {
        if (c == L'\r') continue;
        if (c == L'\n') {
            lines.push_back(current);
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    lines.push_back(current);
    return lines;
}

bool isWordChar(wchar_t c) { return iswalnum(c) || c == L'_'; }

bool isClosingPunctuation(wchar_t c) {
    switch (c) {
        case L'\uFF0C':  // ，
        case L'\u3002':  // 。
        case L'\u3001':  // 、
        case L'\uFF1B':  // ；
        case L'\uFF1A':  // ：
        case L'\uFF01':  // ！
        case L'\uFF1F':  // ？
        case L'\uFF09':  // ）
        case L'\u300B':  // 》
        case L'\u3011':  // 】
        case L'\u300D':  // 」
        case L'\u300F':  // 』
        case L'\u201D':  // ”
        case L'\u2019':  // ’
            return true;
        default:
            return false;
    }
}

bool isOpeningPunctuation(wchar_t c) {
    switch (c) {
        case L'(':
        case L'[':
        case L'{':
        case L'\u2018':  // ‘
        case L'\u201C':  // “
        case L'\u3008':  // 〈
        case L'\u300A':  // 《
        case L'\u300C':  // 「
        case L'\u300E':  // 『
        case L'\u3010':  // 【
        case L'\u3014':  // 〔
        case L'\uFF08':  // （
        case L'\uFF3B':  // ［
        case L'\uFF5B':  // ｛
            return true;
        default:
            return false;
    }
}

// Wide (CJK) characters carry their own break opportunity: a browser may break
// a line between any two of them, which is why a Chinese sentence is not one
// giant "word".
bool isWideChar(wchar_t c) {
    const unsigned int u = static_cast<unsigned int>(c);
    return (u >= 0x1100 && u <= 0x115F) ||  // Hangul Jamo
           (u >= 0x2E80 && u <= 0x303E) ||  // CJK radicals, CJK punctuation
           (u >= 0x3041 && u <= 0x33FF) ||  // kana, CJK compatibility
           (u >= 0x3400 && u <= 0x4DBF) ||  // CJK ext A
           (u >= 0x4E00 && u <= 0x9FFF) ||  // CJK unified ideographs
           (u >= 0xA000 && u <= 0xA4CF) ||  // Yi
           (u >= 0xAC00 && u <= 0xD7A3) ||  // Hangul syllables
           (u >= 0xF900 && u <= 0xFAFF) ||  // CJK compatibility ideographs
           (u >= 0xFE30 && u <= 0xFE4F) ||  // CJK compatibility forms
           (u >= 0xFF00 && u <= 0xFF60) ||  // fullwidth forms
           (u >= 0xFFE0 && u <= 0xFFE6);
}

bool isHighSurrogate(wchar_t c) { return c >= 0xD800 && c <= 0xDBFF; }
bool isLowSurrogate(wchar_t c) { return c >= 0xDC00 && c <= 0xDFFF; }

bool isCodeKeyword(const std::wstring &word) {
    static const wchar_t *const kKeywords[] = {
        L"alignas", L"alignof", L"and", L"asm", L"auto", L"bool", L"break", L"case",
        L"catch", L"char", L"class", L"const", L"constexpr", L"continue", L"default",
        L"delete", L"do", L"double", L"else", L"enum", L"explicit", L"export", L"extern",
        L"false", L"float", L"for", L"friend", L"if", L"inline", L"int", L"long",
        L"mutable", L"namespace", L"new", L"noexcept", L"nullptr", L"operator",
        L"private", L"protected", L"public", L"register", L"return", L"short", L"signed",
        L"sizeof", L"static", L"static_assert", L"struct", L"switch", L"template", L"this",
        L"throw", L"true", L"try", L"typedef", L"typename", L"union", L"unsigned",
        L"using", L"virtual", L"void", L"volatile", L"while",
    };
    for (const wchar_t *keyword : kKeywords) {
        if (word == keyword) return true;
    }
    return false;
}

std::vector<std::pair<std::wstring, TokenRole>> lexCodeLine(const std::wstring &line) {
    std::vector<std::pair<std::wstring, TokenRole>> tokens;
    size_t i = 0;
    bool firstToken = true;
    while (i < line.size()) {
        const wchar_t c = line[i];
        if (c == L'/' && i + 1 < line.size() && line[i + 1] == L'/') {
            tokens.emplace_back(line.substr(i), TokenRole::Comment);
            break;
        }
        if (c == L'"' || c == L'\'') {
            const wchar_t quote = c;
            size_t j = i + 1;
            while (j < line.size()) {
                if (line[j] == L'\\') {
                    j += 2;
                    continue;
                }
                if (line[j] == quote) {
                    ++j;
                    break;
                }
                ++j;
            }
            tokens.emplace_back(line.substr(i, j - i), TokenRole::String);
            i = j;
            firstToken = false;
            continue;
        }
        if (c == L'#' && firstToken) {
            tokens.emplace_back(line.substr(i), TokenRole::Preprocessor);
            break;
        }
        if (iswdigit(c)) {
            size_t j = i;
            while (j < line.size() &&
                   (iswalnum(line[j]) || line[j] == L'.' || line[j] == L'_')) {
                ++j;
            }
            tokens.emplace_back(line.substr(i, j - i), TokenRole::Number);
            i = j;
            firstToken = false;
            continue;
        }
        if (isWordChar(c) && !iswdigit(c)) {
            size_t j = i;
            while (j < line.size() && isWordChar(line[j])) ++j;
            std::wstring word = line.substr(i, j - i);
            TokenRole role = TokenRole::Default;
            if (isCodeKeyword(word)) {
                role = TokenRole::Keyword;
            } else {
                size_t k = j;
                while (k < line.size() && (line[k] == L' ' || line[k] == L'\t')) ++k;
                if (k < line.size() && line[k] == L'(') role = TokenRole::Function;
            }
            tokens.emplace_back(std::move(word), role);
            i = j;
            firstToken = false;
            continue;
        }
        if (iswspace(c)) {
            size_t j = i;
            while (j < line.size() && iswspace(line[j])) ++j;
            tokens.emplace_back(line.substr(i, j - i), TokenRole::Default);
            i = j;
            continue;
        }
        // Single punctuation/operator character. Grouping runs keeps the
        // number of ExtTextOut calls down without changing the colour.
        size_t j = i;
        while (j < line.size() && !iswalnum(line[j]) && !iswspace(line[j]) &&
               line[j] != L'"' && line[j] != L'\'' && line[j] != L'/' && line[j] != L'#') {
            ++j;
        }
        if (j == i) ++j;
        tokens.emplace_back(line.substr(i, j - i), TokenRole::Operator);
        i = j;
        firstToken = false;
    }
    return tokens;
}

HFONT fontFor(const ChatFontSet &fonts, ChatInlineRun::Kind kind) {
    switch (kind) {
        case ChatInlineRun::Kind::Bold: return fonts.bold ? fonts.bold : fonts.body;
        case ChatInlineRun::Kind::Italic: return fonts.italic ? fonts.italic : fonts.body;
        case ChatInlineRun::Kind::BoldItalic:
            return fonts.boldItalic ? fonts.boldItalic : (fonts.bold ? fonts.bold : fonts.body);
        case ChatInlineRun::Kind::Code: return fonts.code ? fonts.code : fonts.body;
        case ChatInlineRun::Kind::Formula:
            return fonts.italic ? fonts.italic : fonts.body;
        default: return fonts.body;
    }
}

COLORREF colorFor(const ChatMarkdownStyle &style, ChatInlineRun::Kind kind) {
    switch (kind) {
        case ChatInlineRun::Kind::Code: return style.codeText;
        case ChatInlineRun::Kind::Link: return style.link;
        case ChatInlineRun::Kind::Formula: return style.text;
        case ChatInlineRun::Kind::Muted: return style.muted;
        default: return style.text;
    }
}

int measureText(HDC dc, HFONT font, const std::wstring &text) {
    if (text.empty()) return 0;
    HGDIOBJ old = SelectObject(dc, font);
    SIZE size{};
    GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size);
    SelectObject(dc, old);
    return size.cx;
}

struct Word {
    std::wstring text;
    ChatInlineRun::Kind kind = ChatInlineRun::Kind::Normal;
    int width = 0;
    int gap = 0;  // space in front of this word (only where the source had one)
    std::wstring url;
};

struct Line {
    std::vector<Word> words;
    int width = 0;
    bool hasText = false;
};

struct ImageData {
    int width = 0;
    int height = 0;
    HBITMAP bitmap = nullptr;
};

IWICImagingFactory *wicFactory() {
    static IWICImagingFactory *factory = nullptr;
    if (!factory) {
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                         IID_PPV_ARGS(&factory));
    }
    return factory;
}

std::wstring resolveImagePath(const std::wstring &base, const std::wstring &source) {
    if (source.empty()) return L"";
    if (source.rfind(L"http://", 0) == 0 || source.rfind(L"https://", 0) == 0 ||
        source.rfind(L"data:", 0) == 0) {
        return L"";
    }
    std::wstring path = source;
    if (path.rfind(L"file:///", 0) == 0) path = path.substr(8);
    std::replace(path.begin(), path.end(), L'/', L'\\');
    if (PathIsRelativeW(path.c_str()) && !base.empty()) {
        wchar_t combined[MAX_PATH]{};
        PathCombineW(combined, base.c_str(), path.c_str());
        path = combined;
    }
    return GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES ? L"" : path;
}

const ImageData *imageInfo(const std::wstring &path) {
    static std::map<std::wstring, ImageData> cache;
    const auto found = cache.find(path);
    if (found != cache.end()) return found->second.bitmap ? &found->second : nullptr;
    ImageData data;
    IWICImagingFactory *factory = wicFactory();
    if (!factory) {
        cache[path] = data;
        return nullptr;
    }
    IWICBitmapDecoder *decoder = nullptr;
    if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                  WICDecodeMetadataCacheOnDemand,
                                                  &decoder))) {
        cache[path] = data;
        return nullptr;
    }
    IWICBitmapFrameDecode *frame = nullptr;
    IWICFormatConverter *converter = nullptr;
    if (SUCCEEDED(decoder->GetFrame(0, &frame)) &&
        SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
        SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA,
                                         WICBitmapDitherTypeNone, nullptr, 0.0,
                                         WICBitmapPaletteTypeCustom))) {
        UINT width = 0, height = 0;
        if (SUCCEEDED(converter->GetSize(&width, &height)) && width > 0 && height > 0) {
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = static_cast<LONG>(width);
            info.bmiHeader.biHeight = -static_cast<LONG>(height);
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            void *bits = nullptr;
            HDC screen = GetDC(nullptr);
            data.bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            ReleaseDC(nullptr, screen);
            if (data.bitmap && bits) {
                const UINT stride = width * 4;
                if (SUCCEEDED(converter->CopyPixels(nullptr, stride, stride * height,
                                                    static_cast<BYTE *>(bits)))) {
                    data.width = static_cast<int>(width);
                    data.height = static_cast<int>(height);
                } else {
                    DeleteObject(data.bitmap);
                    data.bitmap = nullptr;
                }
            }
        }
    }
    if (converter) converter->Release();
    if (frame) frame->Release();
    decoder->Release();
    cache[path] = data;
    return data.bitmap ? &cache[path] : nullptr;
}

struct LaidBlock {
    ChatBlock::Type type = ChatBlock::Type::Paragraph;
    int level = 1;
    int y = 0;
    int height = 0;
    int indent = 0;
    int lineHeight = 20;
    std::wstring marker;
    std::vector<Line> lines;
    std::vector<std::wstring> codeLines;
    std::wstring language;
    int codeIndex = -1;
    bool task = false;
    bool taskChecked = false;
    std::wstring imagePath;
    int imageWidth = 0;
    int imageHeight = 0;
    std::vector<std::vector<std::wstring>> table;
    std::vector<std::vector<std::vector<ChatInlineRun>>> tableRuns;
    std::vector<int> tableAlign;
    bool tableHeader = true;
    std::vector<int> columnWidths;
};

struct Document {
    std::vector<LaidBlock> blocks;
    int height = 0;
    int naturalWidth = 0;
    std::vector<ChatCodeBlockHit> codeBlocks;
    std::vector<ChatLinkHit> links;
};

// One break opportunity: a Latin word kept whole, a single wide (CJK)
// character, or a hard line break from the source.
struct BreakUnit {
    std::wstring text;
    ChatInlineRun::Kind kind = ChatInlineRun::Kind::Normal;
    std::wstring url;
    bool spaceBefore = false;
    bool hardBreak = false;
};

size_t unitLength(const std::wstring &text, size_t at) {
    if (isHighSurrogate(text[at]) && at + 1 < text.size() && isLowSurrogate(text[at + 1])) {
        return 2;
    }
    return 1;
}

// Whitespace-delimited tokenising turned a whole Chinese sentence into one
// "word", so a mixed line ended early ("现在是 23") and the sentence was only
// broken character by character after a forced wrap. A browser breaks between
// any two wide characters instead, so every wide character becomes its own
// unit here, Latin runs stay whole, and a space exists only where the source
// actually had one.
std::vector<BreakUnit> breakUnits(const std::vector<ChatInlineRun> &runs) {
    std::vector<BreakUnit> units;
    for (const ChatInlineRun &run : runs) {
        std::wstring word;          // Latin run: identifiers, URLs, numbers
        bool spacePending = false;  // whitespace seen since the last unit
        auto push = [&](std::wstring text) {
            if (text.empty()) return;
            BreakUnit unit;
            unit.text = std::move(text);
            unit.kind = run.kind;
            unit.url = run.url;
            unit.spaceBefore = spacePending;
            spacePending = false;
            units.push_back(std::move(unit));
        };
        for (size_t at = 0; at < run.text.size();) {
            const size_t step = unitLength(run.text, at);
            const wchar_t c = run.text[at];
            if (step == 1 && c == L'\n') {
                push(word);
                word.clear();
                BreakUnit hard;
                hard.kind = run.kind;
                hard.hardBreak = true;
                units.push_back(std::move(hard));
                spacePending = false;
                ++at;
                continue;
            }
            if (step == 1 && (c == L' ' || c == L'\t')) {
                push(word);
                word.clear();
                spacePending = true;
                ++at;
                continue;
            }
            if (step == 2 || isWideChar(c)) {
                push(word);
                word.clear();
                push(run.text.substr(at, step));
            } else {
                word.append(run.text, at, step);
            }
            at += step;
        }
        push(word);
    }

    // Opening punctuation never ends a line: glue 「, （, “ to the character they
    // open, so a line cannot start after the bracket.
    std::vector<BreakUnit> merged;
    BreakUnit pendingOpen;
    bool havePendingOpen = false;
    for (BreakUnit &unit : units) {
        if (havePendingOpen) {
            if (!unit.hardBreak && !unit.spaceBefore && unit.kind == pendingOpen.kind &&
                unit.url == pendingOpen.url) {
                unit.text = pendingOpen.text + unit.text;
                unit.spaceBefore = pendingOpen.spaceBefore;
                havePendingOpen = false;
            } else {
                merged.push_back(std::move(pendingOpen));
                havePendingOpen = false;
            }
        }
        const bool onlyOpening =
            !unit.hardBreak && !unit.text.empty() &&
            std::all_of(unit.text.begin(), unit.text.end(),
                        [](wchar_t c) { return isOpeningPunctuation(c); });
        if (onlyOpening) {
            pendingOpen = std::move(unit);
            havePendingOpen = true;
            continue;
        }
        merged.push_back(std::move(unit));
    }
    if (havePendingOpen) merged.push_back(std::move(pendingOpen));
    return merged;
}

std::vector<Line> wrapRuns(HDC dc, const std::vector<ChatInlineRun> &runs, int maxWidth,
                           const ChatFontSet &fonts, int lineHeight, HFONT heading = nullptr) {
    std::vector<Line> lines;
    Line current;
    auto flush = [&] {
        lines.push_back(current);
        current = Line{};
    };

    for (const BreakUnit &unit : breakUnits(runs)) {
        if (unit.hardBreak) {
            flush();
            continue;
        }
        const bool headingRun =
            heading && (unit.kind == ChatInlineRun::Kind::Normal ||
                        unit.kind == ChatInlineRun::Kind::Bold ||
                        unit.kind == ChatInlineRun::Kind::Italic ||
                        unit.kind == ChatInlineRun::Kind::BoldItalic);
        HFONT font = headingRun ? heading : fontFor(fonts, unit.kind);
        const int width = measureText(dc, font, unit.text);
        // CJK closing punctuation must not start a line: let it hang on the
        // line it closes, like the browser does.
        const bool hanging = current.hasText && isClosingPunctuation(unit.text[0]);
        if (current.hasText && !hanging) {
            const int space = unit.spaceBefore ? fonts.spaceWidth : 0;
            if (current.width + space + width > maxWidth) flush();
        }
        if (!current.hasText && width > maxWidth && unit.text.size() > 1) {
            // Break an over-long unit (URL, identifier) character by character.
            std::wstring chunk;
            int chunkWidth = 0;
            for (size_t at = 0; at < unit.text.size();) {
                const size_t step = unitLength(unit.text, at);
                std::wstring candidate = chunk;
                candidate.append(unit.text, at, step);
                const int candidateWidth = measureText(dc, font, candidate);
                if (!chunk.empty() && candidateWidth > maxWidth &&
                    !isClosingPunctuation(unit.text[at])) {
                    current.words.push_back(Word{chunk, unit.kind, chunkWidth, 0, unit.url});
                    current.width = chunkWidth;
                    current.hasText = true;
                    flush();
                    chunk.assign(unit.text, at, step);
                    chunkWidth = measureText(dc, font, chunk);
                } else {
                    chunk = std::move(candidate);
                    chunkWidth = candidateWidth;
                }
                at += step;
            }
            if (!chunk.empty()) {
                current.words.push_back(Word{chunk, unit.kind, chunkWidth, 0, unit.url});
                current.width += chunkWidth;
                current.hasText = true;
            }
            continue;
        }
        const int space = (current.hasText && unit.spaceBefore && !hanging) ? fonts.spaceWidth : 0;
        current.words.push_back(Word{unit.text, unit.kind, width, space, unit.url});
        current.width += space + width;
        current.hasText = true;
        if (hanging && current.width > maxWidth) flush();
    }
    if (current.hasText || lines.empty()) flush();
    (void)lineHeight;
    return lines;
}

int lineHeightFor(ChatBlock::Type type, int level, const ChatFontSet &fonts) {
    if (type != ChatBlock::Type::Heading) return fonts.bodyLine;
    const int size = level == 1 ? fonts.h1Size : level == 2 ? fonts.h2Size : fonts.h3Size;
    return std::max(fonts.bodyLine, static_cast<int>(size * 1.5 + 0.5));
}

Document buildDocument(HDC dc, const std::vector<ChatBlock> &blocks, int width,
                       const ChatFontSet &fonts, const ChatMarkdownStyle &style) {
    Document doc;
    int y = 0;
    int codeIndex = 0;

    for (size_t index = 0; index < blocks.size(); ++index) {
        const ChatBlock &block = blocks[index];
        if (block.type == ChatBlock::Type::Heading && y > 0) y += 16;

        LaidBlock laid;
        laid.type = block.type;
        laid.level = block.level;
        laid.task = block.task;
        laid.taskChecked = block.taskChecked;
        laid.y = y;
        laid.lineHeight = lineHeightFor(block.type, block.level, fonts);

        int indent = 0;
        if (block.type == ChatBlock::Type::Bullet) {
            indent = 24 * std::max(1, block.indentLevel + 1);
        }
        if (block.type == ChatBlock::Type::Ordered) {
            indent = 28 * std::max(1, block.indentLevel + 1);
        }
        if (block.type == ChatBlock::Type::Quote) indent = 26;
        laid.indent = indent;

        if (block.type == ChatBlock::Type::Code) {
            laid.codeLines = block.codeLines.empty() ? splitLines(block.code) : block.codeLines;
            if (laid.codeLines.empty()) laid.codeLines.push_back(L"");
            laid.language = block.language;
            const int padding = style.codeBlockPadding;
            laid.height = fonts.codeLine * static_cast<int>(laid.codeLines.size()) + 2 * padding;
            laid.codeIndex = codeIndex++;
            ChatCodeBlockHit hit;
            hit.block = RECT{0, y, width, y + laid.height};
            const int toolbarHeight = style.codeBlockToolbarHeight;
            const int toolbarTop = style.codeBlockToolbarTop;
            const int right = width - 10;
            hit.copy = RECT{right - toolbarHeight, y - toolbarTop, right,
                            y - toolbarTop + toolbarHeight};
            hit.code.clear();
            for (size_t lineIndex = 0; lineIndex < laid.codeLines.size(); ++lineIndex) {
                if (lineIndex > 0) hit.code.push_back(L'\n');
                hit.code += laid.codeLines[lineIndex];
            }
            hit.language = block.language;
            doc.codeBlocks.push_back(std::move(hit));
        } else if (block.type == ChatBlock::Type::Table) {
            laid.table = block.table;
            laid.tableAlign = block.tableAlign;
            laid.tableHeader = block.tableHeader;
            laid.tableRuns.resize(block.table.size());
            size_t columns = 0;
            for (size_t row = 0; row < block.table.size(); ++row) {
                columns = std::max(columns, block.table[row].size());
                laid.tableRuns[row].resize(block.table[row].size());
                for (size_t column = 0; column < block.table[row].size(); ++column) {
                    laid.tableRuns[row][column] = parseChatInline(block.table[row][column]);
                }
            }
            laid.columnWidths.assign(columns, 48);
            const int cellPaddingX = 13;
            for (size_t row = 0; row < laid.tableRuns.size(); ++row) {
                for (size_t column = 0; column < laid.tableRuns[row].size(); ++column) {
                    int widthOfCell = 2 * cellPaddingX;
                    for (const ChatInlineRun &run : laid.tableRuns[row][column]) {
                        HFONT font = fontFor(fonts, run.kind);
                        if (row == 0 && run.kind == ChatInlineRun::Kind::Normal &&
                            fonts.bold) {
                            font = fonts.bold;
                        }
                        widthOfCell += measureText(dc, font, run.text);
                    }
                    laid.columnWidths[column] =
                        std::max(laid.columnWidths[column], widthOfCell);
                }
            }
            int total = 0;
            for (int cellWidth : laid.columnWidths) total += cellWidth;
            if (total > width && total > 0) {
                for (int &cellWidth : laid.columnWidths) {
                    cellWidth = std::max(40, cellWidth * width / total);
                }
                total = 0;
                for (int cellWidth : laid.columnWidths) total += cellWidth;
            }
            laid.height = static_cast<int>(laid.table.size()) * (fonts.bodyLine + 12);
            doc.naturalWidth = std::max(doc.naturalWidth, total);
        } else if (block.type == ChatBlock::Type::Image) {
            laid.imagePath = resolveImagePath(style.imageBasePath, block.imageSource);
            const ImageData *image = laid.imagePath.empty() ? nullptr : imageInfo(laid.imagePath);
            if (image) {
                int drawWidth = image->width;
                int drawHeight = image->height;
                if (drawWidth > width && drawWidth > 0) {
                    drawHeight = drawHeight * width / drawWidth;
                    drawWidth = width;
                }
                const int maxHeight = std::max<int>(320, fonts.bodyLine * 12);
                if (drawHeight > maxHeight && drawHeight > 0) {
                    drawWidth = drawWidth * maxHeight / drawHeight;
                    drawHeight = maxHeight;
                }
                laid.imageWidth = drawWidth;
                laid.imageHeight = drawHeight;
                laid.height = drawHeight;
                doc.naturalWidth = std::max(doc.naturalWidth, drawWidth);
            } else {
                laid.height = fonts.bodyLine * 2;
            }
        } else if (block.type == ChatBlock::Type::Rule) {
            laid.height = 1;
        } else {
            HFONT heading = nullptr;
            if (block.type == ChatBlock::Type::Heading) {
                heading = block.level == 1 ? fonts.h1 : block.level == 2 ? fonts.h2 : fonts.h3;
            }
            laid.lines = wrapRuns(dc, block.runs, std::max(1, width - indent), fonts,
                                  laid.lineHeight, heading);
            laid.height = laid.lineHeight * static_cast<int>(laid.lines.size());
            if (block.type == ChatBlock::Type::Bullet) laid.marker = L"\u2022";
            if (block.type == ChatBlock::Type::Ordered) {
                laid.marker = std::to_wstring(block.level > 0 ? block.level : 1) + L".";
            }
            for (const Line &line : laid.lines) {
                doc.naturalWidth = std::max(doc.naturalWidth, line.width + indent);
            }
            int linkTop = y;
            for (const Line &line : laid.lines) {
                int cursor = indent;
                for (const Word &word : line.words) {
                    cursor += word.gap;
                    if (word.kind == ChatInlineRun::Kind::Link && !word.url.empty()) {
                        doc.links.push_back(ChatLinkHit{
                            RECT{cursor, linkTop, cursor + word.width,
                                 linkTop + laid.lineHeight},
                            word.url});
                    }
                    cursor += word.width;
                }
                linkTop += laid.lineHeight;
            }
        }

        int marginAfter = 16;
        switch (block.type) {
            case ChatBlock::Type::Heading: marginAfter = 8; break;
            case ChatBlock::Type::Bullet:
            case ChatBlock::Type::Ordered: {
                const bool last = index + 1 >= blocks.size();
                const bool nextIsList =
                    !last && (blocks[index + 1].type == ChatBlock::Type::Bullet ||
                              blocks[index + 1].type == ChatBlock::Type::Ordered);
                marginAfter = nextIsList ? 4 : 16;
                break;
            }
            case ChatBlock::Type::Quote: marginAfter = 8; break;
            case ChatBlock::Type::Rule: marginAfter = 16; break;
            default: marginAfter = 16; break;
        }
        y += laid.height;
        if (index + 1 < blocks.size()) y += marginAfter;
        doc.blocks.push_back(std::move(laid));
    }
    doc.height = y;
    doc.naturalWidth = std::min(width, doc.naturalWidth);
    return doc;
}

void fillRoundedRect(HDC dc, const RECT &rect, COLORREF colour, int radius) {
    HBRUSH brush = CreateSolidBrush(colour);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(brush);
}

void frameRoundedRect(HDC dc, const RECT &rect, COLORREF colour, int radius) {
    HPEN pen = CreatePen(PS_SOLID, 1, colour);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

void drawLine(HDC dc, const Line &line, int x, int top, int lineHeight,
              const ChatFontSet &fonts, const ChatMarkdownStyle &style, HFONT heading) {
    int cursor = x;
    for (const Word &word : line.words) {
        // A word's gap belongs in front of it (the source's whitespace).
        cursor += word.gap;
        const bool headingRun =
            heading && (word.kind == ChatInlineRun::Kind::Normal ||
                        word.kind == ChatInlineRun::Kind::Bold ||
                        word.kind == ChatInlineRun::Kind::Italic ||
                        word.kind == ChatInlineRun::Kind::BoldItalic);
        HFONT font = headingRun ? heading : fontFor(fonts, word.kind);
        HGDIOBJ old = SelectObject(dc, font);
        TEXTMETRICW metrics{};
        GetTextMetricsW(dc, &metrics);
        SetTextColor(dc, colorFor(style, word.kind));
        const int textY = top + (lineHeight - metrics.tmHeight) / 2;
        TextOutW(dc, cursor, textY, word.text.c_str(), static_cast<int>(word.text.size()));
        SelectObject(dc, old);
        cursor += word.width;
    }
}

void drawTable(HDC dc, const LaidBlock &block, int originX, int originY,
               const ChatFontSet &fonts, const ChatMarkdownStyle &style) {
    if (block.table.empty() || block.columnWidths.empty()) return;
    const int rowHeight = fonts.bodyLine + 12;
    const int paddingX = 13;
    int tableWidth = 0;
    for (int cellWidth : block.columnWidths) tableWidth += cellWidth;
    RECT tableRect{originX, originY + block.y, originX + tableWidth,
                   originY + block.y + block.height};
    if (block.tableHeader && !block.table.empty()) {
        HBRUSH header = CreateSolidBrush(style.quoteBackground);
        RECT headerRect{tableRect.left, tableRect.top, tableRect.right,
                        tableRect.top + rowHeight};
        FillRect(dc, &headerRect, header);
        DeleteObject(header);
    }

    HPEN pen = CreatePen(PS_SOLID, 1, style.blockBorder);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    for (size_t row = 0; row <= block.table.size(); ++row) {
        const int y = tableRect.top + static_cast<int>(row) * rowHeight;
        MoveToEx(dc, tableRect.left, y, nullptr);
        LineTo(dc, tableRect.right, y);
    }
    int columnX = tableRect.left;
    for (size_t column = 0; column <= block.columnWidths.size(); ++column) {
        MoveToEx(dc, columnX, tableRect.top, nullptr);
        LineTo(dc, columnX, tableRect.bottom);
        if (column < block.columnWidths.size()) columnX += block.columnWidths[column];
    }
    SelectObject(dc, oldPen);
    DeleteObject(pen);

    SetBkMode(dc, TRANSPARENT);
    TEXTMETRICW metrics{};
    HGDIOBJ metricsFont = SelectObject(dc, fonts.body);
    GetTextMetricsW(dc, &metrics);
    SelectObject(dc, metricsFont);
    for (size_t row = 0; row < block.table.size(); ++row) {
        int cellX = tableRect.left;
        const int cellTop = tableRect.top + static_cast<int>(row) * rowHeight;
        for (size_t column = 0; column < block.columnWidths.size(); ++column) {
            RECT cell{cellX + paddingX, cellTop, cellX + block.columnWidths[column] - paddingX,
                      cellTop + rowHeight};
            const bool hasRuns = row < block.tableRuns.size() &&
                                 column < block.tableRuns[row].size();
            if (hasRuns) {
                const auto &runs = block.tableRuns[row][column];
                int total = 0;
                for (const ChatInlineRun &run : runs) {
                    HFONT font = fontFor(fonts, run.kind);
                    if (row == 0 && run.kind == ChatInlineRun::Kind::Normal && fonts.bold) {
                        font = fonts.bold;
                    }
                    total += measureText(dc, font, run.text);
                }
                int x = cell.left;
                if (total < cell.right - cell.left) {
                    const int align =
                        column < block.tableAlign.size() ? block.tableAlign[column] : 0;
                    if (align == 1) x += (cell.right - cell.left - total) / 2;
                    if (align == 2) x += (cell.right - cell.left) - total;
                }
                const int textY = cellTop + (rowHeight - metrics.tmHeight) / 2;
                SaveDC(dc);
                IntersectClipRect(dc, cell.left, cell.top, cell.right, cell.bottom + 2);
                for (const ChatInlineRun &run : runs) {
                    HFONT font = fontFor(fonts, run.kind);
                    if (row == 0 && run.kind == ChatInlineRun::Kind::Normal && fonts.bold) {
                        font = fonts.bold;
                    }
                    HGDIOBJ oldFont = SelectObject(dc, font);
                    SetTextColor(dc, colorFor(style, run.kind));
                    TextOutW(dc, x, textY, run.text.c_str(),
                             static_cast<int>(run.text.size()));
                    x += measureText(dc, font, run.text);
                    SelectObject(dc, oldFont);
                }
                RestoreDC(dc, -1);
            } else if (column < block.table[row].size()) {
                HGDIOBJ oldFont = SelectObject(dc, fonts.body);
                SetTextColor(dc, style.text);
                UINT flags = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX;
                DrawTextW(dc, block.table[row][column].c_str(),
                          static_cast<int>(block.table[row][column].size()), &cell, flags);
                SelectObject(dc, oldFont);
            }
            cellX += block.columnWidths[column];
        }
    }
}

void drawCode(HDC dc, const LaidBlock &block, int originX, int originY, int width,
              const ChatFontSet &fonts, const ChatMarkdownStyle &style, int dpi) {
    const int radius = style.codeBlockRadius;
    const int padding = style.codeBlockPadding;
    RECT rect{originX, originY + block.y, originX + width, originY + block.y + block.height};
    fillRoundedRect(dc, rect, style.codeBackground, radius);
    frameRoundedRect(dc, rect, style.codeBorder, radius);

    SaveDC(dc);
    IntersectClipRect(dc, rect.left + 1, rect.top + 1, rect.right - 1, rect.bottom - 1);
    HGDIOBJ oldFont = SelectObject(dc, fonts.code ? fonts.code : fonts.body);
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    for (size_t i = 0; i < block.codeLines.size(); ++i) {
        const int top = rect.top + padding + static_cast<int>(i) * fonts.codeLine;
        int x = rect.left + padding;
        for (const auto &token : lexCodeLine(block.codeLines[i])) {
            if (token.second == TokenRole::Default) {
                const int defaultRole = static_cast<int>(TokenRole::Default);
                SetTextColor(dc, style.token[defaultRole] ? style.token[defaultRole]
                                                          : style.text);
            } else {
                const int role = static_cast<int>(token.second);
                SetTextColor(dc, style.token[role] ? style.token[role] : style.text);
            }
            TextOutW(dc, x, top + (fonts.codeLine - metrics.tmHeight) / 2, token.first.c_str(),
                     static_cast<int>(token.first.size()));
            SIZE extent{};
            GetTextExtentPoint32W(dc, token.first.c_str(), static_cast<int>(token.first.size()),
                                  &extent);
            x += extent.cx;
        }
    }
    SelectObject(dc, oldFont);
    RestoreDC(dc, -1);
    (void)dpi;
}

void drawCodeToolbar(HDC dc, const LaidBlock &block, const ChatCodeBlockHit &hit,
                     const ChatFontSet &fonts, const ChatMarkdownStyle &style, int dpi) {
    (void)dpi;
    const int radius = style.codeBlockRadius;
    // Language label at the top-left, copy button at the top-right. Both float
    // half a row above the block, matching codeBlockPart.css top: -15px.
    if (!block.language.empty()) {
        std::wstring label = block.language;
        HGDIOBJ oldFont = SelectObject(dc, fonts.small ? fonts.small : fonts.body);
        int textWidth = measureText(dc, fonts.small ? fonts.small : fonts.body, label);
        RECT box{hit.block.left, hit.block.top - 15, hit.block.left + textWidth + 18,
                 hit.block.top + 11};
        fillRoundedRect(dc, box, style.toolbarBackground, radius);
        frameRoundedRect(dc, box, style.toolbarBorder, radius);
        SetTextColor(dc, style.toolbarForeground);
        RECT text = box;
        text.left += 6;
        DrawTextW(dc, label.c_str(), -1, &text,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, oldFont);
    }
    fillRoundedRect(dc, hit.copy, style.toolbarBackground, radius);
    frameRoundedRect(dc, hit.copy, style.toolbarBorder, radius);
    // The copy glyph is drawn by the caller (it owns the asset directory).
}

}  // namespace

std::vector<ChatInlineRun> parseChatInline(const std::wstring &text) {
    std::vector<ChatInlineRun> runs;
    std::wstring normal;
    auto flushNormal = [&] {
        if (!normal.empty()) {
            runs.push_back(ChatInlineRun{normal, ChatInlineRun::Kind::Normal});
            normal.clear();
        }
    };
    size_t i = 0;
    while (i < text.size()) {
        if (text[i] == L'`') {
            size_t end = text.find(L'`', i + 1);
            if (end != std::wstring::npos) {
                flushNormal();
                runs.push_back(ChatInlineRun{text.substr(i + 1, end - i - 1),
                                             ChatInlineRun::Kind::Code});
                i = end + 1;
                continue;
            }
        }
        if (i + 1 < text.size() && text[i] == L'*' && text[i + 1] == L'*') {
            size_t end = text.find(L"**", i + 2);
            if (end != std::wstring::npos) {
                flushNormal();
                runs.push_back(ChatInlineRun{text.substr(i + 2, end - i - 2),
                                             ChatInlineRun::Kind::Bold});
                i = end + 2;
                continue;
            }
        }
        if (text[i] == L'*') {
            size_t end = text.find(L'*', i + 1);
            if (end != std::wstring::npos && end > i + 1) {
                flushNormal();
                runs.push_back(ChatInlineRun{text.substr(i + 1, end - i - 1),
                                             ChatInlineRun::Kind::Italic});
                i = end + 1;
                continue;
            }
        }
        if (text[i] == L'$') {
            size_t end = text.find(L'$', i + 1);
            if (end != std::wstring::npos && end > i + 1) {
                flushNormal();
                ChatInlineRun run;
                run.text = latexToUnicode(text.substr(i + 1, end - i - 1));
                run.kind = ChatInlineRun::Kind::Formula;
                runs.push_back(std::move(run));
                i = end + 1;
                continue;
            }
        }
        if (text[i] == L'[') {
            size_t close = text.find(L']', i + 1);
            if (close != std::wstring::npos && close + 1 < text.size() &&
                text[close + 1] == L'(') {
                size_t paren = text.find(L')', close + 2);
                if (paren != std::wstring::npos) {
                    flushNormal();
                    ChatInlineRun run;
                    run.text = text.substr(i + 1, close - i - 1);
                    run.kind = ChatInlineRun::Kind::Link;
                    run.url = text.substr(close + 2, paren - close - 2);
                    runs.push_back(std::move(run));
                    i = paren + 1;
                    continue;
                }
            }
        }
        normal.push_back(text[i]);
        ++i;
    }
    flushNormal();
    return runs;
}

std::vector<std::wstring> splitTableRow(const std::wstring &line) {
    std::wstring row = trim(line);
    if (!row.empty() && row.front() == L'|') row.erase(row.begin());
    if (!row.empty() && row.back() == L'|') row.pop_back();
    std::vector<std::wstring> cells;
    std::wstring cell;
    for (size_t i = 0; i < row.size(); ++i) {
        if (row[i] == L'\\' && i + 1 < row.size() && row[i + 1] == L'|') {
            cell.push_back(L'|');
            ++i;
        } else if (row[i] == L'|') {
            cells.push_back(trim(cell));
            cell.clear();
        } else {
            cell.push_back(row[i]);
        }
    }
    cells.push_back(trim(cell));
    return cells;
}

bool isTableSeparator(const std::wstring &line) {
    if (line.find(L'|') == std::wstring::npos) return false;
    const std::vector<std::wstring> cells = splitTableRow(line);
    if (cells.empty()) return false;
    for (const std::wstring &cell : cells) {
        if (cell.empty()) return false;
        size_t begin = 0;
        size_t end = cell.size();
        if (cell[begin] == L':') ++begin;
        if (end > begin && cell[end - 1] == L':') --end;
        if (begin >= end) return false;
        for (size_t i = begin; i < end; ++i) {
            if (cell[i] != L'-') return false;
        }
    }
    return true;
}

std::wstring htmlDecode(std::wstring text) {
    static const std::pair<const wchar_t *, const wchar_t *> entities[] = {
        {L"&amp;", L"&"}, {L"&lt;", L"<"}, {L"&gt;", L">"},
        {L"&quot;", L"\""}, {L"&#39;", L"'"},
        {L"&nbsp;", L" "},
    };
    for (const auto &[from, to] : entities) text = replaceAll(text, from, to);
    return text;
}

bool looksLikeHtml(const std::wstring &line) {
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        if (line[i] == L'<' && (iswalpha(line[i + 1]) || line[i + 1] == L'/')) {
            return line.find(L'>', i + 1) != std::wstring::npos;
        }
    }
    return false;
}

std::wstring htmlLineToMarkdown(std::wstring line) {
    if (!looksLikeHtml(line)) return line;
    // Very small HTML subset, enough for README-style documents. Scripts/styles
    // are dropped, not executed.
    if (line.find(L"<script") != std::wstring::npos ||
        line.find(L"<style") != std::wstring::npos) {
        return L"";
    }
    for (int level = 1; level <= 6; ++level) {
        const std::wstring open = L"<h" + std::to_wstring(level);
        const std::wstring close = L"</h" + std::to_wstring(level) + L">";
        if (line.find(open) != std::wstring::npos) {
            const size_t start = line.find(L'>', line.find(open));
            const size_t end = line.find(close);
            if (start != std::wstring::npos && end != std::wstring::npos) {
                std::wstring content = line.substr(start + 1, end - start - 1);
                return std::wstring(static_cast<size_t>(level), L'#') + L" " +
                       htmlLineToMarkdown(content);
            }
        }
    }
    line = replaceAll(line, L"<br>", L" ");
    line = replaceAll(line, L"<br/>", L" ");
    line = replaceAll(line, L"<br />", L" ");
    // <img src="..." alt="...">
    size_t image = line.find(L"<img");
    while (image != std::wstring::npos) {
        const size_t end = line.find(L'>', image);
        if (end == std::wstring::npos) break;
        std::wstring tag = line.substr(image, end - image + 1);
        auto attr = [&](const wchar_t *name) -> std::wstring {
            const std::wstring key = std::wstring(name) + L"=";
            size_t at = tag.find(key);
            if (at == std::wstring::npos) return {};
            at += key.size();
            if (at >= tag.size()) return {};
            const wchar_t quote = tag[at];
            if (quote != L'"' && quote != L'\'') return {};
            const size_t close = tag.find(quote, at + 1);
            return close == std::wstring::npos ? std::wstring{}
                                               : tag.substr(at + 1, close - at - 1);
        };
        const std::wstring source = attr(L"src");
        const std::wstring alt = attr(L"alt");
        line.replace(image, end - image + 1,
                     L"![" + alt + L"](" + source + L")");
        image = line.find(L"<img", image + 1);
    }
    // <a href="url">text</a>
    size_t anchor = line.find(L"<a ");
    while (anchor != std::wstring::npos) {
        const size_t openEnd = line.find(L'>', anchor);
        const size_t close = line.find(L"</a>", openEnd + 1);
        if (openEnd == std::wstring::npos || close == std::wstring::npos) break;
        std::wstring tag = line.substr(anchor, openEnd - anchor + 1);
        const size_t href = tag.find(L"href=");
        std::wstring url;
        if (href != std::wstring::npos) {
            const size_t at = href + 5;
            const wchar_t quote = at < tag.size() ? tag[at] : L'"';
            const size_t endQuote = tag.find(quote, at + 1);
            if (endQuote != std::wstring::npos) url = tag.substr(at + 1, endQuote - at - 1);
        }
        const std::wstring label = line.substr(openEnd + 1, close - openEnd - 1);
        line.replace(anchor, close + 4 - anchor, L"[" + label + L"](" + url + L")");
        anchor = line.find(L"<a ", anchor + 1);
    }
    line = replaceAll(line, L"<strong>", L"**");
    line = replaceAll(line, L"</strong>", L"**");
    line = replaceAll(line, L"<b>", L"**");
    line = replaceAll(line, L"</b>", L"**");
    line = replaceAll(line, L"<em>", L"*");
    line = replaceAll(line, L"</em>", L"*");
    line = replaceAll(line, L"<i>", L"*");
    line = replaceAll(line, L"</i>", L"*");
    line = replaceAll(line, L"<code>", L"`");
    line = replaceAll(line, L"</code>", L"`");
    line = replaceAll(line, L"<li>", L"- ");
    line = replaceAll(line, L"</li>", L"");
    // Strip the remaining tags.
    std::wstring out;
    bool inTag = false;
    for (wchar_t c : line) {
        if (c == L'<') {
            inTag = true;
        } else if (c == L'>' && inTag) {
            inTag = false;
        } else if (!inTag) {
            out.push_back(c);
        }
    }
    return htmlDecode(out);
}

std::vector<ChatBlock> parseChatMarkdown(const std::wstring &markdown) {
    std::vector<ChatBlock> blocks;
    const std::vector<std::wstring> lines = splitLines(markdown);
    std::wstring paragraph;
    bool inCode = false;
    ChatBlock code;
    bool haveParagraph = false;

    auto flushParagraph = [&] {
        if (!haveParagraph) return;
        ChatBlock block;
        block.type = ChatBlock::Type::Paragraph;
        block.runs = parseChatInline(paragraph);
        blocks.push_back(std::move(block));
        paragraph.clear();
        haveParagraph = false;
    };

    for (size_t lineIndex = 0; lineIndex < lines.size(); ++lineIndex) {
        const std::wstring &raw = lines[lineIndex];
        if (inCode) {
            if (startsWith(trim(raw), L"```")) {
                inCode = false;
                code.code.clear();
                for (const std::wstring &line : code.codeLines) {
                    if (!code.code.empty()) code.code.push_back(L'\n');
                    code.code += line;
                }
                blocks.push_back(std::move(code));
                code = ChatBlock{};
            } else {
                code.codeLines.push_back(raw);
            }
            continue;
        }

        std::wstring line = htmlLineToMarkdown(trim(raw));
        size_t leading = 0;
        for (wchar_t c : raw) {
            if (c == L'\t') {
                leading += 2;
            } else if (c == L' ') {
                ++leading;
            } else {
                break;
            }
        }
        const int indentLevel = static_cast<int>(leading / 2);
        if (startsWith(line, L"```")) {
            flushParagraph();
            inCode = true;
            code = ChatBlock{};
            code.type = ChatBlock::Type::Code;
            code.language = trim(line.substr(3));
            continue;
        }
        if (line.empty()) {
            flushParagraph();
            continue;
        }
        if (line == L"---" || line == L"***" || line == L"___") {
            flushParagraph();
            ChatBlock block;
            block.type = ChatBlock::Type::Rule;
            blocks.push_back(std::move(block));
            continue;
        }
        if (line[0] == L'#') {
            size_t level = 0;
            while (level < line.size() && level < 3 && line[level] == L'#') ++level;
            if (level > 0 && level < line.size() && line[level] == L' ') {
                flushParagraph();
                ChatBlock block;
                block.type = ChatBlock::Type::Heading;
                block.level = static_cast<int>(level);
                block.runs = parseChatInline(trim(line.substr(level + 1)));
                blocks.push_back(std::move(block));
                continue;
            }
        }
        if (line[0] == L'>') {
            flushParagraph();
            std::wstring quote = trim(line.substr(1));
            ChatBlock block;
            block.type = ChatBlock::Type::Quote;
            block.runs = parseChatInline(quote);
            if (block.runs.empty()) block.runs.push_back(ChatInlineRun{L"", ChatInlineRun::Kind::Normal});
            for (auto &run : block.runs) run.kind = ChatInlineRun::Kind::Muted;
            blocks.push_back(std::move(block));
            continue;
        }
        if ((line[0] == L'-' || line[0] == L'*') && line.size() > 1 &&
            (line[1] == L' ' || line[1] == L'\t')) {
            flushParagraph();
            ChatBlock block;
            block.type = ChatBlock::Type::Bullet;
            block.indentLevel = indentLevel;
            std::wstring content = trim(line.substr(1));
            if (content.size() >= 4 && content[0] == L'[' &&
                (content[1] == L' ' || content[1] == L'x' || content[1] == L'X') &&
                content[2] == L']' && (content[3] == L' ' || content[3] == L'\t')) {
                block.task = true;
                block.taskChecked = content[1] == L'x' || content[1] == L'X';
                content = trim(content.substr(3));
            }
            block.runs = parseChatInline(content);
            blocks.push_back(std::move(block));
            continue;
        }
        size_t digits = 0;
        while (digits < line.size() && iswdigit(line[digits])) ++digits;
        if (digits > 0 && digits + 1 < line.size() && line[digits] == L'.' &&
            line[digits + 1] == L' ') {
            flushParagraph();
            int number = 0;
            for (size_t d = 0; d < digits; ++d) {
                number = number * 10 + static_cast<int>(line[d] - L'0');
            }
            ChatBlock block;
            block.type = ChatBlock::Type::Ordered;
            block.level = number;
            block.indentLevel = indentLevel;
            block.runs = parseChatInline(trim(line.substr(digits + 2)));
            blocks.push_back(std::move(block));
            continue;
        }
        if (line.find(L'|') != std::wstring::npos && lineIndex + 1 < lines.size() &&
            isTableSeparator(trim(lines[lineIndex + 1]))) {
            std::vector<std::wstring> header = splitTableRow(line);
            const std::vector<std::wstring> separator =
                splitTableRow(trim(lines[lineIndex + 1]));
            if (!header.empty() && header.size() == separator.size()) {
                flushParagraph();
                ChatBlock block;
                block.type = ChatBlock::Type::Table;
                block.table.push_back(header);
                for (const std::wstring &cell : separator) {
                    const bool left = !cell.empty() && cell.front() == L':';
                    const bool right = !cell.empty() && cell.back() == L':';
                    block.tableAlign.push_back(left && right ? 1 : right ? 2 : 0);
                }
                size_t rowIndex = lineIndex + 2;
                while (rowIndex < lines.size()) {
                    if (trim(lines[rowIndex]).empty()) break;
                    std::vector<std::wstring> cells = splitTableRow(lines[rowIndex]);
                    if (cells.size() < header.size()) cells.resize(header.size());
                    if (cells.size() > header.size()) cells.resize(header.size());
                    block.table.push_back(std::move(cells));
                    ++rowIndex;
                }
                blocks.push_back(std::move(block));
                lineIndex = rowIndex > 0 ? rowIndex - 1 : lineIndex;
                continue;
            }
        }
        if (line.size() >= 4 && startsWith(line, L"$$") && line.substr(line.size() - 2) == L"$$") {
            flushParagraph();
            ChatBlock block;
            block.type = ChatBlock::Type::Paragraph;
            ChatInlineRun run;
            run.kind = ChatInlineRun::Kind::Formula;
            run.text = latexToUnicode(line.substr(2, line.size() - 4));
            block.runs.push_back(std::move(run));
            blocks.push_back(std::move(block));
            continue;
        }
        if (line.size() > 4 && line[0] == L'!' && line[1] == L'[') {
            const size_t close = line.find(L"](", 2);
            const size_t end = close == std::wstring::npos
                                   ? std::wstring::npos
                                   : line.find(L')', close + 2);
            if (close != std::wstring::npos && end != std::wstring::npos) {
                flushParagraph();
                ChatBlock block;
                block.type = ChatBlock::Type::Image;
                block.imageAlt = line.substr(2, close - 2);
                block.imageSource = line.substr(close + 2, end - close - 2);
                blocks.push_back(std::move(block));
                continue;
            }
        }
        if (haveParagraph) paragraph.push_back(L' ');
        paragraph += line;
        haveParagraph = true;
    }
    if (inCode) {
        code.code.clear();
        for (const std::wstring &line : code.codeLines) {
            if (!code.code.empty()) code.code.push_back(L'\n');
            code.code += line;
        }
        blocks.push_back(std::move(code));
    }
    flushParagraph();
    return blocks;
}

bool sameFonts(const ChatFontSet &a, const ChatFontSet &b) {
    return a.body == b.body && a.bold == b.bold && a.italic == b.italic &&
           a.boldItalic == b.boldItalic && a.h1 == b.h1 && a.h2 == b.h2 && a.h3 == b.h3 &&
           a.code == b.code && a.small == b.small && a.bodyLine == b.bodyLine &&
           a.codeLine == b.codeLine && a.bodySize == b.bodySize &&
           a.smallSize == b.smallSize && a.h1Size == b.h1Size && a.h2Size == b.h2Size &&
           a.h3Size == b.h3Size && a.spaceWidth == b.spaceWidth;
}

bool sameStyle(const ChatMarkdownStyle &a, const ChatMarkdownStyle &b) {
    if (a.text != b.text || a.muted != b.muted || a.link != b.link ||
        a.codeText != b.codeText || a.codeBackground != b.codeBackground ||
        a.codeBorder != b.codeBorder || a.blockBorder != b.blockBorder ||
        a.quoteBackground != b.quoteBackground || a.quoteBorder != b.quoteBorder ||
        a.toolbarBackground != b.toolbarBackground || a.toolbarForeground != b.toolbarForeground ||
        a.toolbarBorder != b.toolbarBorder || a.codeBlockRadius != b.codeBlockRadius ||
        a.codeBlockPadding != b.codeBlockPadding ||
        a.codeBlockToolbarHeight != b.codeBlockToolbarHeight ||
        a.codeBlockToolbarTop != b.codeBlockToolbarTop || a.headingRules != b.headingRules ||
        a.imageBasePath != b.imageBasePath) {
        return false;
    }
    for (int i = 0; i < static_cast<int>(TokenRole::Count); ++i) {
        if (a.token[i] != b.token[i]) return false;
    }
    return true;
}

// Layout cache. Opaque in the header (see chatmarkdown.hpp); the Markdown
// preview holds one so a repaint reuses the measured blocks.
int g_chatMarkdownLayouts = 0;

struct ChatMarkdownCache {
    std::wstring text;
    int width = 0;
    int dpi = 0;
    ChatFontSet fonts{};
    ChatMarkdownStyle style{};
    Document doc;
    bool valid = false;
};

ChatMarkdownCache *createChatMarkdownCache() { return new ChatMarkdownCache(); }

void destroyChatMarkdownCache(ChatMarkdownCache *cache) { delete cache; }

void resetChatMarkdownCache(ChatMarkdownCache *cache) {
    if (!cache) return;
    cache->valid = false;
    cache->text.clear();
    cache->doc = Document{};
}

ChatMarkdownResult layoutChatMarkdown(HDC dc, const std::wstring &markdown, int width,
                                      const ChatFontSet &fonts, const ChatMarkdownStyle &style,
                                      int dpi, bool paint, int x, int y, int hoverCodeBlock) {
    return layoutChatMarkdownCached(dc, nullptr, markdown, width, fonts, style, dpi, paint, x, y,
                                    hoverCodeBlock, 0, 0);
}

int chatMarkdownLayouts() { return g_chatMarkdownLayouts; }

ChatMarkdownResult layoutChatMarkdownCached(HDC dc, ChatMarkdownCache *cache,
                                            const std::wstring &markdown, int width,
                                            const ChatFontSet &fonts,
                                            const ChatMarkdownStyle &style, int dpi, bool paint,
                                            int x, int y, int hoverCodeBlock, int clipTop,
                                            int clipBottom) {
    ChatMarkdownResult result;
    if (!dc || width <= 0) return result;

    // The Markdown preview repaints on every scroll step and used to re-parse and
    // re-wrap the whole document each time, which is what made a long file feel
    // like it was dragging. A cache hit reuses the measured blocks and only draws
    // the part that is on screen.
    Document owned;
    const Document *document = nullptr;
    if (cache && cache->valid && cache->width == width && cache->dpi == dpi &&
        cache->text == markdown && sameFonts(cache->fonts, fonts) &&
        sameStyle(cache->style, style)) {
        document = &cache->doc;
    } else {
        ++g_chatMarkdownLayouts;
        const std::vector<ChatBlock> blocks = parseChatMarkdown(markdown);
        Document built = buildDocument(dc, blocks, width, fonts, style);
        if (cache) {
            cache->text = markdown;
            cache->width = width;
            cache->dpi = dpi;
            cache->fonts = fonts;
            cache->style = style;
            cache->doc = std::move(built);
            cache->valid = true;
            document = &cache->doc;
        } else {
            owned = std::move(built);
            document = &owned;
        }
    }
    const Document &doc = *document;
    result.height = doc.height;
    result.naturalWidth = doc.naturalWidth;
    result.codeBlocks = doc.codeBlocks;
    result.links = doc.links;
    if (!paint) {
        for (auto &hit : result.codeBlocks) {
            hit.block.left += x;
            hit.block.right += x;
            hit.block.top += y;
            hit.block.bottom += y;
            hit.copy.left += x;
            hit.copy.right += x;
            hit.copy.top += y;
            hit.copy.bottom += y;
        }
        for (auto &link : result.links) {
            link.rect.left += x;
            link.rect.right += x;
            link.rect.top += y;
            link.rect.bottom += y;
        }
        return result;
    }

    SetBkMode(dc, TRANSPARENT);
    for (const LaidBlock &block : doc.blocks) {
        if (clipBottom > clipTop) {
            // clipTop/clipBottom are document coordinates (scroll_ - paddingTop),
            // the same space as block.y. Adding `y` (the paint translation) here
            // compared screen coordinates against document ones: once scrolled
            // past ~1.5 screens the visible blocks fell outside the window and
            // the preview went blank until the scroll slowed down.
            const int contentTop = block.y;
            const int contentBottom = contentTop + std::max<int>(block.height, 1);
            if (contentBottom <= clipTop || contentTop >= clipBottom) continue;
        }
        if (block.type == ChatBlock::Type::Image) {
            const ImageData *image =
                block.imagePath.empty() ? nullptr : imageInfo(block.imagePath);
            if (image && image->bitmap) {
                HDC memory = CreateCompatibleDC(dc);
                HGDIOBJ old = SelectObject(memory, image->bitmap);
                SetStretchBltMode(dc, HALFTONE);
                BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
                AlphaBlend(dc, x, y + block.y, block.imageWidth, block.imageHeight, memory, 0,
                           0, image->width, image->height, blend);
                SelectObject(memory, old);
                DeleteDC(memory);
            } else {
                std::wstring alt = block.imagePath.empty() ? L"[image]"
                                                            : std::wstring(T(Str::ImageUnavailable));
                HGDIOBJ oldFont = SelectObject(dc, fonts.body);
                SetTextColor(dc, style.muted);
                RECT box{x, y + block.y, x + width, y + block.y + block.height};
                DrawTextW(dc, alt.c_str(), -1, &box,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                SelectObject(dc, oldFont);
            }
            continue;
        }
        if (block.type == ChatBlock::Type::Table) {
            drawTable(dc, block, x, y, fonts, style);
            continue;
        } else if (block.type == ChatBlock::Type::Code) {
            drawCode(dc, block, x, y, width, fonts, style, dpi);
            if (block.codeIndex >= 0 &&
                block.codeIndex < static_cast<int>(doc.codeBlocks.size()) &&
                block.codeIndex == hoverCodeBlock) {
                ChatCodeBlockHit hit = doc.codeBlocks[block.codeIndex];
                OffsetRect(&hit.block, x, y);
                OffsetRect(&hit.copy, x, y);
                drawCodeToolbar(dc, block, hit, fonts, style, dpi);
            }
            continue;
        }
        if (block.type == ChatBlock::Type::Rule) {
            RECT line{x, y + block.y, x + width, y + block.y + 1};
            HBRUSH brush = CreateSolidBrush(style.blockBorder);
            FillRect(dc, &line, brush);
            DeleteObject(brush);
            continue;
        }
        if (block.type == ChatBlock::Type::Quote) {
            RECT background{x, y + block.y, x + width, y + block.y + block.height};
            HBRUSH brush = CreateSolidBrush(style.quoteBackground);
            FillRect(dc, &background, brush);
            DeleteObject(brush);
            RECT bar{background.left, background.top, background.left + 5, background.bottom};
            HBRUSH barBrush = CreateSolidBrush(style.quoteBorder);
            FillRect(dc, &bar, barBrush);
            DeleteObject(barBrush);
        }
        HFONT heading = nullptr;
        if (block.type == ChatBlock::Type::Heading) {
            heading = block.level == 1 ? fonts.h1 : block.level == 2 ? fonts.h2 : fonts.h3;
        }
        int lineTop = y + block.y;
        for (const Line &line : block.lines) {
            drawLine(dc, line, x + block.indent, lineTop, block.lineHeight, fonts, style,
                     heading);
            lineTop += block.lineHeight;
        }
        if (style.headingRules && block.type == ChatBlock::Type::Heading &&
            block.level <= 2) {
            RECT rule{x + block.indent, y + block.y + block.height - 1, x + width,
                      y + block.y + block.height};
            HBRUSH brush = CreateSolidBrush(style.blockBorder);
            FillRect(dc, &rule, brush);
            DeleteObject(brush);
        }
        if (block.task) {
            HGDIOBJ oldFont = SelectObject(dc, fonts.body);
            SetTextColor(dc, block.taskChecked ? style.link : style.muted);
            const wchar_t *box = block.taskChecked ? L"\u2611" : L"\u2610";
            TextOutW(dc, x + 4, y + block.y + (block.height - fonts.bodySize) / 2,
                     box, 1);
            SelectObject(dc, oldFont);
        } else if (!block.marker.empty()) {
            HGDIOBJ oldFont = SelectObject(dc, fonts.body);
            SetTextColor(dc, style.text);
            const int markerX =
                block.type == ChatBlock::Type::Ordered ? std::max(4, block.indent - 24)
                                                       : std::max(4, block.indent - 20);
            TextOutW(dc, x + markerX,
                     lineTop - block.lineHeight +
                         (block.lineHeight - fonts.bodySize) / 2,
                     block.marker.c_str(), static_cast<int>(block.marker.size()));
            SelectObject(dc, oldFont);
        }
    }
    for (auto &hit : result.codeBlocks) {
        hit.block.left += x;
        hit.block.right += x;
        hit.block.top += y;
        hit.block.bottom += y;
        hit.copy.left += x;
        hit.copy.right += x;
        hit.copy.top += y;
        hit.copy.bottom += y;
    }
    return result;
}

std::vector<ChatWrappedLine> chatMarkdownLines(HDC dc, const std::wstring &markdown, int width,
                                               const ChatFontSet &fonts,
                                               const ChatMarkdownStyle &style) {
    std::vector<ChatWrappedLine> out;
    if (!dc || width <= 0) return out;
    const std::vector<ChatBlock> blocks = parseChatMarkdown(markdown);
    const Document doc = buildDocument(dc, blocks, width, fonts, style);
    for (const LaidBlock &block : doc.blocks) {
        for (size_t i = 0; i < block.lines.size(); ++i) {
            const Line &line = block.lines[i];
            ChatWrappedLine wrapped;
            wrapped.width = line.width;
            wrapped.indent = block.indent;
            wrapped.lastInBlock = i + 1 == block.lines.size();
            for (const Word &word : line.words) {
                if (word.gap > 0 && !wrapped.text.empty()) wrapped.text.push_back(L' ');
                wrapped.text += word.text;
            }
            out.push_back(std::move(wrapped));
        }
    }
    return out;
}

}  // namespace nc
