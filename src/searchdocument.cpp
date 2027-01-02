#include "searchdocument.hpp"

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <map>
#include <string>
#include <utility>

#include "i18n.hpp"
#include "strconv.hpp"

namespace nc {
namespace {

struct SourceLine {
    size_t start = 0;
    size_t length = 0;
};

struct OutputLine {
    std::string text;
    bool match = false;
    std::vector<std::pair<size_t, size_t>> spans;  // byte offsets inside `text`
};

bool isSeparator(wchar_t c) { return c == L'\\' || c == L'/'; }

bool samePathChar(wchar_t a, wchar_t b) { return towlower(a) == towlower(b); }

std::vector<SourceLine> splitSourceLines(const std::string &text) {
    std::vector<SourceLine> lines;
    size_t start = 0;
    while (start < text.size()) {
        const size_t newline = text.find('\n', start);
        size_t end = newline == std::string::npos ? text.size() : newline;
        if (end > start && text[end - 1] == '\r') --end;
        lines.push_back({start, end - start});
        if (newline == std::string::npos) break;
        start = newline + 1;
    }
    return lines;
}

std::wstring countText(int count, Str one, Str many) {
    if (count == 1) return T(one);
    wchar_t buffer[96]{};
    swprintf_s(buffer, T(many), count);
    return buffer;
}

std::string lineNumberPrefix(int line, int width, bool match) {
    const std::string number = std::to_string(line);
    const size_t padding = static_cast<size_t>(std::max(0, width - static_cast<int>(number.size())));
    return "  " + std::string(padding, ' ') + number + (match ? ": " : "  ");
}

int digits(int value) {
    int width = 1;
    while (value >= 10) {
        value /= 10;
        ++width;
    }
    return width;
}

void appendLine(std::string *text, const std::string &line) {
    if (!text->empty()) text->push_back('\n');
    text->append(line);
}

// The longest result line number in a file controls the width of every prefix
// in that block (searchEditorSerialization.ts longestLineNumber). The match
// spans computed below decide that width, not the context lines.

void addContext(std::map<int, OutputLine> *lines, const std::vector<SourceLine> &source,
                const std::string &text, int around, int context, bool below) {
    const int start = below ? around + 1 : around - context;
    const int end = below ? around + context : around - 1;
    for (int line = start; line <= end; ++line) {
        if (line < 1 || static_cast<size_t>(line) > source.size()) continue;
        OutputLine &out = (*lines)[line];
        if (!out.match && out.text.empty()) {
            out.text.assign(text, source[static_cast<size_t>(line - 1)].start,
                            source[static_cast<size_t>(line - 1)].length);
        }
    }
}

}  // namespace

std::wstring searchEditorLocationLabel(const std::wstring &root, const std::wstring &path) {
    std::wstring out = path;
    size_t rootLength = root.size();
    while (rootLength > 0 && isSeparator(root[rootLength - 1])) --rootLength;
    bool inside = rootLength > 0 && path.size() >= rootLength;
    for (size_t i = 0; inside && i < rootLength; ++i) {
        if (!samePathChar(root[i], path[i])) inside = false;
    }
    if (inside && path.size() > rootLength && !isSeparator(path[rootLength])) inside = false;
    if (inside) {
        out = path.substr(rootLength);
        while (!out.empty() && isSeparator(out.front())) out.erase(out.begin());
    }
    for (wchar_t &c : out) {
        if (c == L'/') c = L'\\';
    }
    return out;
}

std::wstring searchEditorTitle(const std::wstring &query) {
    size_t start = 0, end = query.size();
    while (start < end && iswspace(query[start])) ++start;
    while (end > start && iswspace(query[end - 1])) --end;
    if (start == end) return T(Str::SearchViewTitle);

    std::wstring shown = query.substr(start, end - start);
    // SearchEditorInput.getName(maxLength = 12): the query is trimmed to 12
    // characters, not the whole "Search: ..." label.
    constexpr size_t kQueryLabelLength = 12;
    if (shown.size() >= kQueryLabelLength) {
        shown = shown.substr(0, kQueryLabelLength - 3) + L"...";
    }
    wchar_t buffer[160]{};
    swprintf_s(buffer, T(Str::SearchTitleWithQuery), shown.c_str());
    return buffer;
}

bool parseSearchEditorResultLine(const std::string &line, int *sourceLine,
                                 int *metadataOffset) {
    if (!sourceLine || !metadataOffset) return false;
    size_t i = 0;
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    const size_t digits = i;
    long long number = 0;
    while (i < line.size() && line[i] >= '0' && line[i] <= '9') {
        number = number * 10 + (line[i] - '0');
        if (number > 1000000000) return false;
        ++i;
    }
    if (i == digits || number <= 0) return false;
    const bool match = i + 1 < line.size() && line[i] == ':' && line[i + 1] == ' ';
    const bool context = i + 1 < line.size() && line[i] == ' ' && line[i + 1] == ' ';
    if (!match && !context) return false;
    *sourceLine = static_cast<int>(number);
    *metadataOffset = static_cast<int>(i + 2);
    return true;
}

SearchDocument buildSearchDocument(const std::vector<SearchFileResult> &files,
                                   const SearchDocumentOptions &options,
                                   const SearchDocumentReader &reader) {
    SearchDocument document;
    int totalMatches = 0;
    for (const SearchFileResult &file : files) {
        totalMatches += static_cast<int>(file.matches.size());
    }

    std::wstring summary;
    if (totalMatches == 0) {
        summary = T(Str::SearchEditorNoResults);
    } else {
        const std::wstring resultCount =
            countText(totalMatches, Str::SearchEditorOneResult, Str::SearchEditorManyResults);
        const std::wstring fileCount = countText(static_cast<int>(files.size()),
                                                 Str::SearchEditorOneFile, Str::SearchEditorManyFiles);
        summary = resultCount + L" - " + fileCount;
    }
    appendLine(&document.text, narrowUtf8(summary));
    if (options.limitHit) {
        appendLine(&document.text, narrowUtf8(T(Str::SearchEditorLimitWarning)));
    }
    appendLine(&document.text, "");

    const int context = std::max(0, options.contextLines);
    for (const SearchFileResult &file : files) {
        if (file.matches.empty()) continue;

        std::string sourceText;
        std::vector<SourceLine> source;
        const bool loaded = reader && reader(file.path, &sourceText);
        if (loaded) source = splitSourceLines(sourceText);

        std::map<int, OutputLine> lines;
        for (const SearchMatch &match : file.matches) {
            const int firstIndex = match.line - 1;
            const bool validLine = loaded && firstIndex >= 0 &&
                                   static_cast<size_t>(firstIndex) < source.size();
            if (!validLine) {
                // The file could not be read or changed under the results. Keep
                // the matched line from the engine's preview instead of dropping
                // the result, just as the previous list did.
                OutputLine &out = lines[match.line];
                if (out.text.empty()) out.text = match.preview;
                out.match = true;
                size_t start = std::min(match.previewStart, match.preview.size());
                size_t length = std::min(match.length, match.preview.size() - start);
                if (length > 0) out.spans.emplace_back(start, length);
                continue;
            }

            int lineIndex = firstIndex;
            int lastTouched = firstIndex;
            size_t remaining = match.length;
            size_t column = static_cast<size_t>(std::max(0, match.column - 1));
            for (;;) {
                if (lineIndex < 0 || static_cast<size_t>(lineIndex) >= source.size()) break;
                const SourceLine &line = source[static_cast<size_t>(lineIndex)];
                if (column > line.length) column = line.length;
                OutputLine &out = lines[lineIndex + 1];
                if (out.text.empty()) out.text.assign(sourceText, line.start, line.length);
                out.match = true;
                lastTouched = lineIndex;

                const size_t room = line.length - column;
                const size_t take = std::min(remaining, room);
                if (take > 0) out.spans.emplace_back(column, take);
                if (remaining <= room) break;

                remaining -= room;
                // The range includes the line break. Our line table excludes it,
                // so consume the real CR/LF bytes before moving to the next line.
                const size_t newlineAt = line.start + line.length;
                size_t newlineLength = 1;
                if (newlineAt < sourceText.size() && sourceText[newlineAt] == '\r') newlineLength = 2;
                if (remaining <= newlineLength) break;
                remaining -= newlineLength;
                ++lineIndex;
                column = 0;
            }

            if (context > 0) {
                addContext(&lines, source, sourceText, match.line, context, false);
                addContext(&lines, source, sourceText, lastTouched + 1, context, true);
            }
        }

        if (lines.empty()) continue;
        int widthLine = 1;
        for (const auto &entry : lines) {
            if (entry.second.match) widthLine = std::max(widthLine, entry.first);
        }
        const int width = digits(widthLine);

        appendLine(&document.text, narrowUtf8(searchEditorLocationLabel(options.root, file.path)) + ":");
        int lastPrinted = -1;
        for (auto &entry : lines) {
            OutputLine &line = entry.second;
            if (!line.match && lastPrinted >= 0 && entry.first > lastPrinted + 1) {
                appendLine(&document.text, "");
            }
            const std::string prefix = lineNumberPrefix(entry.first, width, line.match);
            if (!document.text.empty()) document.text.push_back('\n');
            const size_t lineStart = document.text.size();
            document.text += prefix;
            document.text += line.text;
            for (const auto &span : line.spans) {
                if (span.second == 0) continue;
                SearchDocumentMatch range;
                range.offset = lineStart + prefix.size() + span.first;
                range.length = span.second;
                document.matches.push_back(range);
            }
            lastPrinted = entry.first;
        }
        // flattenSearchResultSerializations() appends a blank line after every
        // file block.
        appendLine(&document.text, "");
    }

    return document;
}

}  // namespace nc
