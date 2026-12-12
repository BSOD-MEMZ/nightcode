// NightCode - the apply_patch tool's patch dialect.
//
// A restatement of DeepSeek Harness' `apply_patch` (dsh-tool-fs), whose patch
// format is the Codex one:
//
//   *** Begin Patch
//   *** Add File: path/to/new.txt
//   +first line
//   *** Update File: path/to/existing.txt
//   @@ optional anchor context
//    unchanged line
//   -removed line
//   +added line
//   *** Move to: path/to/renamed.txt
//   *** Delete File: path/to/gone.txt
//   *** End Patch
//
// The guarantees the tool description promises, reproduced here because they are
// the reason the model can retry safely:
//
//   * the whole patch is checked first (syntax, hunk matching, missing files) and
//     a rejected patch changes nothing;
//   * once applying starts, operations run in order and stop at the first
//     failure, and are not rolled back.
//
// The matcher is the risky part, so it is a pure module with no Win32: the file
// system arrives as three callbacks and tests/applypatch_test.cpp drives it
// against in-memory files.
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace nc {

// Where the patch reads and writes. Paths are the patch's own strings: this
// module does not resolve them, normalise them or fence them into a workspace.
// The caller (the tool) does that, so nothing here needs an OS.
struct PatchFileSystem {
    std::function<bool(const std::string &path, std::string &text)> read;
    std::function<bool(const std::string &path, const std::string &text)> write;
    std::function<bool(const std::string &path)> remove;
};

enum class PatchOp { Add, Update, Delete };

struct PatchOutcome {
    bool ok = false;
    // Filled when ok is false. Names the file (and the hunk's line) that failed,
    // because "patch failed" alone leaves the model with nothing to retry against.
    std::string error;
    // One row per operation that succeeded or would succeed, e.g.
    // "update index.html", "add src/new.cpp", "move a.txt -> b.txt".
    std::vector<std::string> changes;

    std::string summary() const;
};

// Parses and validates `patch`, then applies it through `fs`. With dryRun the
// validation and hunk matching still run, but nothing is written: that is the
// "check the whole patch first" step, exposed so a caller can preview it.
PatchOutcome applyPatchText(const std::string &patch, const PatchFileSystem &fs,
                            bool dryRun);

// Splits text into lines the way the patch format counts them: "\n" separated,
// a trailing newline produces no extra empty line, and "\r\n" endings are
// normalised away. Exposed because the hunk matcher and its callers must agree
// on exactly this definition.
std::vector<std::string> patchSplitLines(const std::string &text);
std::string patchJoinLines(const std::vector<std::string> &lines, bool trailingNewline);

}  // namespace nc
