#include "htmlpath.hpp"

#include <algorithm>
#include <cctype>

namespace nc {
namespace {

std::string lowerAscii(const std::string &text) {
    std::string out = text;
    for (char &c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

bool startsWith(const std::string &text, const char *prefix) {
    const size_t length = std::char_traits<char>::length(prefix);
    return text.size() >= length && text.compare(0, length, prefix) == 0;
}

bool endsWithNoCase(const std::string &text, const std::string &suffix) {
    if (text.size() < suffix.size()) return false;
    const size_t offset = text.size() - suffix.size();
    for (size_t i = 0; i < suffix.size(); ++i) {
        const unsigned char a = static_cast<unsigned char>(text[offset + i]);
        const unsigned char b = static_cast<unsigned char>(suffix[i]);
        if (std::tolower(a) != std::tolower(b)) return false;
    }
    return true;
}

// dataManager.ts PATH_TAG_AND_ATTR, plus the unconditional src/href rule.
struct PathAttribute {
    const char *tag;
    const char *attributes;  // space separated; nullptr = every element
};

const PathAttribute kPathAttributes[] = {
    {nullptr, "src href"},
    {"a", "href"},
    {"area", "href"},
    {"body", "background"},
    {"blockquote", "cite"},
    {"del", "cite"},
    {"form", "action"},
    {"frame", "src longdesc"},
    {"img", "src longdesc"},
    {"ins", "cite"},
    {"link", "href"},
    {"object", "data"},
    {"q", "cite"},
    {"script", "src"},
    {"audio", "src"},
    {"button", "formaction"},
    {"command", "icon"},
    {"embed", "src"},
    {"html", "manifest"},
    {"input", "src formaction"},
    {"source", "src"},
    {"track", "src"},
    {"video", "src poster"},
};

}  // namespace

bool isPathAttribute(const std::string &tag, const std::string &attribute) {
    const std::string name = lowerAscii(attribute);
    const std::string element = lowerAscii(tag);
    for (const PathAttribute &entry : kPathAttributes) {
        if (entry.tag && element != entry.tag) continue;
        std::string list = entry.attributes;
        size_t start = 0;
        while (start < list.size()) {
            const size_t end = list.find(' ', start);
            const std::string candidate =
                list.substr(start, end == std::string::npos ? std::string::npos : end - start);
            if (!candidate.empty() && candidate == name) return true;
            if (end == std::string::npos) break;
            start = end + 1;
        }
    }
    return false;
}

bool isCompletablePath(const std::string &value) {
    if (startsWith(value, "http") || startsWith(value, "https") || startsWith(value, "//")) {
        return false;
    }
    return true;
}

std::string pathDirectoryPart(const std::string &valueBeforeCaret) {
    const size_t slash = valueBeforeCaret.rfind('/');
    if (slash == std::string::npos) return std::string();
    return valueBeforeCaret.substr(0, slash + 1);
}

std::string pathFileNamePart(const std::string &valueBeforeCaret) {
    const size_t slash = valueBeforeCaret.rfind('/');
    if (slash == std::string::npos) return valueBeforeCaret;
    return valueBeforeCaret.substr(slash + 1);
}

std::vector<std::string> pathExtensionPriority(const std::string &tag,
                                               const std::string &attribute,
                                               const std::string &rel) {
    const std::string element = lowerAscii(tag);
    const std::string name = lowerAscii(attribute);
    std::string relValue = lowerAscii(rel);
    if (!relValue.empty() && (relValue.front() == '"' || relValue.front() == '\'')) {
        relValue = relValue.substr(1, relValue.size() - 2);
    }
    if (element == "link" && name == "href") {
        if (relValue == "stylesheet") return {".css", ".scss", ".sass", ".less"};
        if (relValue == "icon" || relValue == "apple-touch-icon") {
            return {".ico", ".png", ".svg", ".jpg", ".jpeg", ".gif", ".webp"};
        }
    }
    if (element == "script" && name == "src") {
        return {".js", ".mjs", ".cjs", ".ts", ".tsx", ".jsx"};
    }
    if (element == "img" && name == "src") {
        return {".png", ".jpg", ".jpeg", ".gif", ".svg", ".webp", ".bmp", ".ico"};
    }
    if (element == "video" && name == "src") {
        return {".mp4", ".webm", ".ogg", ".mov", ".avi"};
    }
    if (element == "audio" && name == "src") {
        return {".mp3", ".wav", ".ogg", ".m4a", ".aac", ".flac"};
    }
    return {};
}

bool hasExtension(const std::string &name, const std::vector<std::string> &extensions) {
    for (const std::string &extension : extensions) {
        if (endsWithNoCase(name, extension)) return true;
    }
    return false;
}

}  // namespace nc
