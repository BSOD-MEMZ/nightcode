// apply_patch dialect tests. Pure: the file system is a std::map, so every
// promise in the tool description (validate first, match uniquely, keep line
// endings, stop at the first failure) is checked without touching disk.
#include "../src/applypatch.hpp"

#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

struct MemoryFs {
    std::map<std::string, std::string> files;

    nc::PatchFileSystem system() {
        nc::PatchFileSystem fs;
        fs.read = [this](const std::string &path, std::string &text) {
            auto found = files.find(path);
            if (found == files.end()) return false;
            text = found->second;
            return true;
        };
        fs.write = [this](const std::string &path, const std::string &text) {
            files[path] = text;
            return true;
        };
        fs.remove = [this](const std::string &path) { return files.erase(path) > 0; };
        return fs;
    }
};

const char *kBody = "alpha\nbeta\ngamma\n";

}  // namespace

int main() {
    using namespace nc;

    // ---- line splitting is the one definition everyone agrees on --------
    {
        const std::vector<std::string> lines = patchSplitLines("a\nb\n");
        check(lines.size() == 2, "split: trailing newline adds no line");
        check(patchSplitLines("a\r\nb\r\n").size() == 2, "split: CRLF counts as one break");
        check(patchSplitLines("").empty(), "split: empty text has no lines");
        check(patchSplitLines("a\n\nb").size() == 3, "split: a blank line is a line");
        check(patchJoinLines({"a", "b"}, true) == "a\nb\n", "join: trailing newline");
        check(patchJoinLines({"a", "b"}, false) == "a\nb", "join: no trailing newline");
    }

    // ---- a simple update keeps the file's CRLF endings ------------------
    {
        MemoryFs fs;
        fs.files["a.txt"] = "alpha\r\nbeta\r\ngamma\r\n";
        const std::string patch =
            "*** Begin Patch\n"
            "*** Update File: a.txt\n"
            " alpha\n"
            "-beta\n"
            "+BETA\n"
            " gamma\n"
            "*** End Patch\n";
        const PatchOutcome outcome = applyPatchText(patch, fs.system(), false);
        check(outcome.ok, "update: applies");
        check(outcome.error.empty(), "update: no error");
        check(fs.files["a.txt"] == "alpha\r\nBETA\r\ngamma\r\n",
              "update: CRLF endings are preserved");
        check(outcome.changes.size() == 1 && outcome.changes.front() == "update a.txt",
              "update: reports the change");
    }

    // ---- add, then delete ------------------------------------------------
    {
        MemoryFs fs;
        const std::string patch =
            "*** Begin Patch\n"
            "*** Add File: new/one.txt\n"
            "+hello\n"
            "+world\n"
            "*** End Patch\n";
        const PatchOutcome outcome = applyPatchText(patch, fs.system(), false);
        check(outcome.ok, "add: applies");
        check(fs.files["new/one.txt"] == "hello\nworld\n", "add: writes the body");

        MemoryFs second;
        second.files["gone.txt"] = "x\n";
        const std::string removal =
            "*** Begin Patch\n"
            "*** Delete File: gone.txt\n"
            "*** End Patch\n";
        const PatchOutcome deleted = applyPatchText(removal, second.system(), false);
        check(deleted.ok, "delete: applies");
        check(second.files.count("gone.txt") == 0, "delete: removes the file");
    }

    // ---- move ------------------------------------------------------------
    {
        MemoryFs fs;
        fs.files["a.txt"] = kBody;
        const std::string patch =
            "*** Begin Patch\n"
            "*** Update File: a.txt\n"
            "*** Move to: b.txt\n"
            "@@ beta\n"
            "-beta\n"
            "+BETA\n"
            "*** End Patch\n";
        const PatchOutcome outcome = applyPatchText(patch, fs.system(), false);
        check(outcome.ok, "move: applies");
        check(fs.files.count("a.txt") == 0, "move: removes the source");
        check(fs.files["b.txt"] == "alpha\nBETA\ngamma\n", "move: writes the destination");
        check(!outcome.changes.empty() && outcome.changes.front() == "move a.txt -> b.txt",
              "move: reports the change");
    }

    // ---- @@ anchors make an otherwise ambiguous hunk unique --------------
    {
        MemoryFs fs;
        fs.files["a.txt"] = "x\nbeta\nx\nbeta\n";
        const std::string ambiguous =
            "*** Begin Patch\n"
            "*** Update File: a.txt\n"
            "-beta\n"
            "+BETA\n"
            "*** End Patch\n";
        const PatchOutcome rejected = applyPatchText(ambiguous, fs.system(), false);
        check(!rejected.ok, "hunk: an ambiguous hunk is rejected");
        check(rejected.error.find("2 places") != std::string::npos,
              "hunk: the error counts the matches");
        check(fs.files["a.txt"] == "x\nbeta\nx\nbeta\n",
              "hunk: a rejected patch changes nothing");

        const std::string anchored =
            "*** Begin Patch\n"
            "*** Update File: a.txt\n"
            "@@ beta\n"
            "-beta\n"
            "+BETA\n"
            "*** End Patch\n";
        const PatchOutcome stillAmbiguous = applyPatchText(anchored, fs.system(), false);
        check(!stillAmbiguous.ok && stillAmbiguous.error.find("ambiguous") != std::string::npos,
              "hunk: an ambiguous anchor is rejected");

        const std::string unique =
            "*** Begin Patch\n"
            "*** Update File: a.txt\n"
            "-x\n"
            "-beta\n"
            "+x\n"
            "+BETA\n"
            "*** End Patch\n";
        fs.files["a.txt"] = "y\nbeta\nx\nbeta\n";
        const PatchOutcome applied = applyPatchText(unique, fs.system(), false);
        check(applied.ok, "hunk: a two-line context disambiguates");
        check(fs.files["a.txt"] == "y\nbeta\nx\nBETA\n", "hunk: only the right place changes");
    }

    // ---- validation happens before any write ----------------------------
    {
        MemoryFs fs;
        fs.files["a.txt"] = kBody;
        const std::string patch =
            "*** Begin Patch\n"
            "*** Update File: a.txt\n"
            "-alpha\n"
            "+ALPHA\n"
            "*** Update File: missing.txt\n"
            "-x\n"
            "+y\n"
            "*** End Patch\n";
        const PatchOutcome outcome = applyPatchText(patch, fs.system(), false);
        check(!outcome.ok, "validate: a missing file rejects the whole patch");
        check(fs.files["a.txt"] == kBody, "validate: the first file is left untouched");
    }

    // ---- dry run reports the changes without writing --------------------
    {
        MemoryFs fs;
        fs.files["a.txt"] = kBody;
        const std::string patch =
            "*** Begin Patch\n"
            "*** Update File: a.txt\n"
            "-alpha\n"
            "+ALPHA\n"
            "*** End Patch\n";
        const PatchOutcome preview = applyPatchText(patch, fs.system(), true);
        check(preview.ok, "dry run: validates");
        check(preview.changes.size() == 1, "dry run: reports the change");
        check(fs.files["a.txt"] == kBody, "dry run: writes nothing");
    }

    // ---- malformed input names the offending line -----------------------
    {
        MemoryFs fs;
        const PatchOutcome noBegin = applyPatchText("*** Update File: a.txt\n", fs.system(), false);
        check(!noBegin.ok && noBegin.error.find("Begin Patch") != std::string::npos,
              "parse: a missing Begin header is reported");

        const PatchOutcome noEnd = applyPatchText(
            "*** Begin Patch\n*** Update File: a.txt\n", fs.system(), false);
        check(!noEnd.ok && noEnd.error.find("End Patch") != std::string::npos,
              "parse: a missing End header is reported");

        const PatchOutcome badPrefix = applyPatchText(
            "*** Begin Patch\n*** Update File: a.txt\n@@\n=x\n*** End Patch\n", fs.system(),
            false);
        check(!badPrefix.ok && badPrefix.error.find("patch line 4") != std::string::npos,
              "parse: a bad body prefix names its patch line");
    }

    // ---- an insertion at the end of a file ------------------------------
    {
        MemoryFs fs;
        fs.files["a.txt"] = "one\ntwo\n";
        const std::string patch =
            "*** Begin Patch\n"
            "*** Update File: a.txt\n"
            "@@\n"
            " two\n"
            "+three\n"
            "*** End of File\n"
            "*** End Patch\n";
        const PatchOutcome outcome = applyPatchText(patch, fs.system(), false);
        check(outcome.ok, "append: applies at the end of the file");
        check(fs.files["a.txt"] == "one\ntwo\nthree\n", "append: the new line is last");
    }

    // ---- adds then updates the file it just added -----------------------
    {
        MemoryFs fs;
        const std::string patch =
            "*** Begin Patch\n"
            "*** Add File: a.txt\n"
            "+one\n"
            "*** Update File: a.txt\n"
            "-one\n"
            "+two\n"
            "*** End Patch\n";
        const PatchOutcome outcome = applyPatchText(patch, fs.system(), false);
        check(outcome.ok, "chain: an update sees the earlier add");
        check(fs.files["a.txt"] == "two\n", "chain: the update wins");
    }

    if (failures == 0) {
        std::printf("applypatch_test: all checks passed\n");
        return 0;
    }
    std::printf("applypatch_test: %d failure(s)\n", failures);
    return 1;
}
