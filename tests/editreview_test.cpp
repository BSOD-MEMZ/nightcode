// AI edit review model: hunk building, per-hunk decisions and raw line endings.
// deps: diff.cpp
#include <cstdio>
#include <initializer_list>
#include <string>
#include <vector>

#include "editreview.hpp"

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

nc::ReviewFile proposal(const std::wstring &path, const std::string &base,
                        const std::string &proposed, bool isNew = false,
                        bool isDelete = false, bool binary = false) {
    nc::ReviewFile file;
    file.path = path;
    file.baseText = base;
    file.proposedText = proposed;
    file.isNew = isNew;
    file.isDelete = isDelete;
    file.binary = binary;
    return file;
}

std::vector<std::string> raw(std::initializer_list<const char *> items) {
    return std::vector<std::string>(items.begin(), items.end());
}

}  // namespace

int main() {
    using namespace nc;

    // ---- empty input, unchanged files, null error pointer -----------------
    {
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({}, review, &error), "an empty proposal list builds");
        check(error.empty(), "an empty proposal list clears the error");
        check(review.files.empty() && review.added == 0 && review.removed == 0,
              "an empty proposal list has no files or totals");
    }
    {
        const ReviewFile file = proposal(L"same.txt", "a\nb\nc\n", "a\nb\nc\n");
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "base == proposed builds");
        check(error.empty(), "base == proposed clears the error");
        check(review.files.size() == 1, "base == proposed keeps the file entry");
        check(review.files[0].hunks.empty(), "base == proposed has no hunks");
        check(review.added == 0 && review.removed == 0,
              "base == proposed adds and removes nothing");
        check(acceptedText(review.files[0]) == file.baseText,
              "base == proposed reconstructs the base");
        check(review.files[0].path == L"same.txt", "the path is preserved");
        check(review.files[0].baseText == file.baseText &&
                  review.files[0].proposedText == file.proposedText,
              "both texts are preserved");
        check(review.files[0].path == L"same.txt" && !review.files[0].isNew &&
                  !review.files[0].isDelete && !review.files[0].binary,
              "the file flags are preserved");
        check(buildEditReview({proposal(L"nullerr.txt", "a\n", "A\n")}, review, nullptr),
              "a null error pointer is accepted on success");
    }

    // ---- one modification -------------------------------------------------
    {
        const ReviewFile file =
            proposal(L"one.txt", "alpha\nbeta\ngamma\n", "alpha\nBETA\ngamma\n");
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "one modification builds");
        check(error.empty(), "one modification clears the error");
        ReviewFile &out = review.files[0];
        check(out.hunks.size() == 1, "one modification makes one hunk");
        const ReviewHunk &h = out.hunks[0];
        check(h.oldStart == 1 && h.oldCount == 1, "the hunk covers base line 1");
        check(h.newStart == 1 && h.newCount == 1, "the hunk covers proposed line 1");
        check(h.oldLines == raw({"beta\n"}), "the hunk stores the raw old line");
        check(h.newLines == raw({"BETA\n"}), "the hunk stores the raw new line");
        check(h.accepted, "a built hunk starts accepted");
        check(review.added == 1 && review.removed == 1,
              "a modification counts one added and one removed line");
        check(acceptedText(out) == file.proposedText,
              "all accepted reproduces the proposal");
        out.hunks[0].accepted = false;
        check(acceptedText(out) == file.baseText, "all rejected restores the base");
    }

    // ---- add-only and delete-only hunks -----------------------------------
    {
        const ReviewFile file = proposal(L"add.txt", "a\nc\n", "a\nb\nc\n");
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "an add-only hunk builds");
        check(error.empty(), "an add-only hunk clears the error");
        ReviewFile &out = review.files[0];
        check(out.hunks.size() == 1, "an add-only hunk is one hunk");
        const ReviewHunk &h = out.hunks[0];
        check(h.oldStart == 1 && h.oldCount == 0, "the insertion starts after base line 0");
        check(h.newStart == 1 && h.newCount == 1, "the insertion covers proposed line 1");
        check(h.oldLines.empty(), "an add-only hunk has no old lines");
        check(h.newLines == raw({"b\n"}), "an add-only hunk stores the added line raw");
        check(review.added == 1 && review.removed == 0,
              "an add-only hunk counts one added line");
        check(acceptedText(out) == "a\nb\nc\n", "the added line applies");
        out.hunks[0].accepted = false;
        check(acceptedText(out) == "a\nc\n", "rejecting the add-only hunk restores the base");
    }
    {
        const ReviewFile file = proposal(L"del.txt", "a\nb\nc\n", "a\nc\n");
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "a delete-only hunk builds");
        check(error.empty(), "a delete-only hunk clears the error");
        ReviewFile &out = review.files[0];
        check(out.hunks.size() == 1, "a delete-only hunk is one hunk");
        const ReviewHunk &h = out.hunks[0];
        check(h.oldStart == 1 && h.oldCount == 1, "the deletion covers base line 1");
        check(h.newStart == 1 && h.newCount == 0, "the deletion has no proposed lines");
        check(h.oldLines == raw({"b\n"}), "a delete-only hunk stores the removed line raw");
        check(h.newLines.empty(), "a delete-only hunk has no new lines");
        check(review.added == 0 && review.removed == 1,
              "a delete-only hunk counts one removed line");
        check(acceptedText(out) == "a\nc\n", "the deletion applies");
        out.hunks[0].accepted = false;
        check(acceptedText(out) == "a\nb\nc\n",
              "rejecting the delete-only hunk restores the base");
    }

    // ---- insertion positions at the start and at the end -------------------
    {
        ReviewFile file = proposal(L"start.txt", "a\n", "x\na\n");
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "an insertion at the start builds");
        check(error.empty(), "an insertion at the start clears the error");
        check(review.files[0].hunks.size() == 1, "an insertion at the start is one hunk");
        const ReviewHunk &h = review.files[0].hunks[0];
        check(h.oldStart == 0 && h.oldCount == 0 && h.newStart == 0 && h.newCount == 1,
              "an insertion at the start uses position 0");
        check(h.newLines == raw({"x\n"}), "the inserted first line is stored raw");
        check(acceptedText(review.files[0]) == "x\na\n",
              "the insertion at the start reconstructs");
    }
    {
        ReviewFile file = proposal(L"end.txt", "a\nb\n", "a\nb\nc\n");
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "an append builds");
        check(error.empty(), "an append clears the error");
        check(review.files[0].hunks.size() == 1, "an append is one hunk");
        const ReviewHunk &h = review.files[0].hunks[0];
        check(h.oldStart == 2 && h.oldCount == 0 && h.newStart == 2 && h.newCount == 1,
              "an append uses the line count as its insertion point");
        check(h.newLines == raw({"c\n"}), "the appended line is stored raw");
        check(acceptedText(review.files[0]) == "a\nb\nc\n", "the append reconstructs");
    }

    // ---- multiple hunks and per-hunk accept/reject ------------------------
    {
        const std::string base = "a\nb\nc\nd\ne\nf\n";
        const std::string proposed = "A\nb\nc\nd\nE\nf\n";
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({proposal(L"multi.txt", base, proposed)}, review, &error),
              "multiple hunks build");
        check(error.empty(), "multiple hunks clear the error");
        ReviewFile &file = review.files[0];
        check(file.hunks.size() == 2, "two separate changes make two hunks");
        const ReviewHunk &first = file.hunks[0];
        const ReviewHunk &second = file.hunks[1];
        check(first.oldStart == 0 && first.oldCount == 1 && first.newStart == 0 &&
                  first.newCount == 1,
              "the first hunk covers line 0");
        check(second.oldStart == 4 && second.oldCount == 1 && second.newStart == 4 &&
                  second.newCount == 1,
              "the second hunk covers line 4");
        check(first.oldLines == raw({"a\n"}) && first.newLines == raw({"A\n"}),
              "the first hunk stores its raw lines");
        check(second.oldLines == raw({"e\n"}) && second.newLines == raw({"E\n"}),
              "the second hunk stores its raw lines");
        check(review.added == 2 && review.removed == 2, "both hunks are counted");
        check(acceptedText(file) == proposed, "both accepted reproduces the proposal");

        file.hunks[0].accepted = false;
        check(acceptedText(file) == "a\nb\nc\nd\nE\nf\n",
              "accepting only the second hunk applies just that change");
        file.hunks[0].accepted = true;
        file.hunks[1].accepted = false;
        check(acceptedText(file) == "A\nb\nc\nd\ne\nf\n",
              "accepting only the first hunk applies just that change");
        file.hunks[0].accepted = false;
        check(acceptedText(file) == base, "rejecting both hunks restores the base");
    }

    // ---- adjacent changes merge, unequal runs keep both sides --------------
    {
        const ReviewFile file = proposal(L"adjacent.txt", "a\nb\nc\n", "A\nB\nc\n");
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "adjacent changes build");
        check(error.empty(), "adjacent changes clear the error");
        check(review.files[0].hunks.size() == 1, "adjacent changes are one hunk");
        const ReviewHunk &h = review.files[0].hunks[0];
        check(h.oldStart == 0 && h.oldCount == 2 && h.newStart == 0 && h.newCount == 2,
              "the adjacent hunk spans both lines");
        check(h.oldLines == raw({"a\n", "b\n"}), "the adjacent hunk stores both old lines");
        check(h.newLines == raw({"A\n", "B\n"}), "the adjacent hunk stores both new lines");
        check(acceptedText(review.files[0]) == "A\nB\nc\n",
              "accepting adjacent changes reconstructs the proposal");
    }
    {
        const ReviewFile file =
            proposal(L"run.txt", "a\nx\ny\nz\n", "a\np\nq\nr\ns\nz\n");
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "an unequal run builds");
        check(error.empty(), "an unequal run clears the error");
        check(review.files[0].hunks.size() == 1, "the unequal run is one hunk");
        const ReviewHunk &h = review.files[0].hunks[0];
        check(h.oldStart == 1 && h.oldCount == 2 && h.newStart == 1 && h.newCount == 4,
              "the unequal hunk counts two old and four new lines");
        check(h.oldLines == raw({"x\n", "y\n"}), "the unequal hunk stores its old lines");
        check(h.newLines == raw({"p\n", "q\n", "r\n", "s\n"}),
              "the unequal hunk stores its new lines");
        check(review.added == 4 && review.removed == 2, "the unequal run counts 4 added, 2 removed");
        check(acceptedText(review.files[0]) == "a\np\nq\nr\ns\nz\n",
              "the unequal run accepted reconstructs the proposal");
    }

    // ---- CRLF: content change and insertion -------------------------------
    {
        const std::string base = "alpha\r\nbeta\r\ngamma\r\n";
        const std::string proposed = "alpha\r\nBETA\r\ngamma\r\n";
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({proposal(L"crlf.txt", base, proposed)}, review, &error),
              "a CRLF modification builds");
        check(error.empty(), "a CRLF modification clears the error");
        ReviewFile &out = review.files[0];
        check(out.hunks.size() == 1, "a CRLF modification is one hunk");
        const ReviewHunk &h = out.hunks[0];
        check(h.oldLines == raw({"beta\r\n"}), "the old CRLF line keeps its terminator");
        check(h.newLines == raw({"BETA\r\n"}), "the new CRLF line keeps its terminator");
        check(acceptedText(out) == proposed, "CRLF accepted reconstructs the proposal");
        out.hunks[0].accepted = false;
        check(acceptedText(out) == base, "CRLF rejected reconstructs the base");
    }
    {
        const ReviewFile file = proposal(L"crlfadd.txt", "a\r\nb\r\n", "a\r\nnew\r\nb\r\n");
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "a CRLF insertion builds");
        check(error.empty(), "a CRLF insertion clears the error");
        check(review.files[0].hunks.size() == 1, "a CRLF insertion is one hunk");
        check(review.files[0].hunks[0].oldLines.empty() &&
                  review.files[0].hunks[0].newLines == raw({"new\r\n"}),
              "the inserted CRLF line is stored raw");
        check(acceptedText(review.files[0]) == "a\r\nnew\r\nb\r\n",
              "the CRLF insertion reconstructs");
    }

    // ---- line-ending-only changes are recoverable too ----------------------
    {
        // Content is identical; only the line endings changed. The proposal must
        // still be recoverable, so the raw difference has to be a hunk.
        const std::string base = "a\r\nb\r\n";
        const std::string proposed = "a\nb\n";
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({proposal(L"eol.txt", base, proposed)}, review, &error),
              "an EOL-only change builds");
        check(error.empty(), "an EOL-only change clears the error");
        ReviewFile &out = review.files[0];
        check(out.hunks.size() == 1, "an EOL-only change makes one hunk");
        const ReviewHunk &h = out.hunks[0];
        check(h.oldStart == 0 && h.oldCount == 2 && h.newStart == 0 && h.newCount == 2,
              "the EOL-only hunk covers both lines");
        check(h.oldLines == raw({"a\r\n", "b\r\n"}), "the EOL-only old lines keep CRLF");
        check(h.newLines == raw({"a\n", "b\n"}), "the EOL-only new lines use LF");
        check(review.added == 2 && review.removed == 2, "EOL-only lines are counted");
        check(acceptedText(out) == proposed, "EOL-only accepted reconstructs the proposal");
        out.hunks[0].accepted = false;
        check(acceptedText(out) == base, "EOL-only rejected reconstructs the base");
    }

    // ---- missing final newline ---------------------------------------------
    {
        const ReviewFile file = proposal(L"nonl.txt", "a\nb", "a\nB");
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "a modification without a final newline builds");
        check(error.empty(), "a modification without a final newline clears the error");
        ReviewFile &out = review.files[0];
        check(out.hunks.size() == 1, "the no-final-newline modification is one hunk");
        check(out.hunks[0].oldLines == raw({"b"}) && out.hunks[0].newLines == raw({"B"}),
              "the final line has no terminator on either side");
        check(acceptedText(out) == "a\nB", "accepted keeps the missing final newline");
        out.hunks[0].accepted = false;
        check(acceptedText(out) == "a\nb",
              "rejected restores the raw base without a final newline");
    }
    {
        // Adding a final newline is itself a change.
        const ReviewFile file = proposal(L"addnl.txt", "a\nb", "a\nb\n");
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "adding a final newline builds");
        check(error.empty(), "adding a final newline clears the error");
        ReviewFile &out = review.files[0];
        check(out.hunks.size() == 1, "adding a final newline is one hunk");
        check(out.hunks[0].oldStart == 1 && out.hunks[0].oldCount == 1 &&
                  out.hunks[0].newStart == 1 && out.hunks[0].newCount == 1,
              "the final-newline hunk covers the last line");
        check(out.hunks[0].oldLines == raw({"b"}) && out.hunks[0].newLines == raw({"b\n"}),
              "the final-newline hunk stores the raw lines");
        check(acceptedText(out) == "a\nb\n", "accepting adds the final newline");
        out.hunks[0].accepted = false;
        check(acceptedText(out) == "a\nb", "rejecting removes the added final newline");
    }
    {
        // Removing a final newline.
        const ReviewFile file = proposal(L"dropnl.txt", "a\nb\n", "a\nb");
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "removing a final newline builds");
        check(error.empty(), "removing a final newline clears the error");
        ReviewFile &out = review.files[0];
        check(out.hunks.size() == 1 && out.hunks[0].oldLines == raw({"b\n"}) &&
                  out.hunks[0].newLines == raw({"b"}),
              "removing a final newline changes the last raw line");
        check(acceptedText(out) == "a\nb", "accepting removes the final newline");
        out.hunks[0].accepted = false;
        check(acceptedText(out) == "a\nb\n", "rejecting restores the final newline");
    }
    {
        // Appending after a last line with no newline: the old last line has to
        // gain one, or the new line would be glued onto it.
        const ReviewFile file = proposal(L"appendnonl.txt", "a\nb", "a\nb\nc\n");
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error),
              "an append after a no-newline tail builds");
        check(error.empty(), "an append after a no-newline tail clears the error");
        ReviewFile &out = review.files[0];
        check(out.hunks.size() == 1, "the append plus newline is one hunk");
        check(out.hunks[0].oldStart == 1 && out.hunks[0].oldCount == 1 &&
                  out.hunks[0].newStart == 1 && out.hunks[0].newCount == 2,
              "the hunk replaces the old tail with the tail plus the new line");
        check(out.hunks[0].oldLines == raw({"b"}) &&
                  out.hunks[0].newLines == raw({"b\n", "c\n"}),
              "the old tail gains its newline and the new line is appended raw");
        check(acceptedText(out) == "a\nb\nc\n", "the appended text reconstructs exactly");
        out.hunks[0].accepted = false;
        check(acceptedText(out) == "a\nb", "rejecting restores the unterminated tail");
    }

    // ---- new files ---------------------------------------------------------
    {
        ReviewFile file = proposal(L"new.txt", "", "one\ntwo\n", true);
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "a new file builds");
        check(error.empty(), "a new file clears the error");
        ReviewFile &out = review.files[0];
        check(out.isNew && !out.isDelete, "the new flag is preserved");
        check(out.hunks.size() == 1, "a new file is one add hunk");
        const ReviewHunk &h = out.hunks[0];
        check(h.oldStart == 0 && h.oldCount == 0 && h.newStart == 0 && h.newCount == 2,
              "the new-file hunk adds from position 0");
        check(h.oldLines.empty() && h.newLines == raw({"one\n", "two\n"}),
              "the new-file hunk carries every line raw");
        check(review.added == 2 && review.removed == 0,
              "a new file counts its lines as added");
        check(acceptedText(out) == "one\ntwo\n", "the accepted new file is the proposal");
        out.hunks[0].accepted = false;
        check(acceptedText(out) == "", "rejecting the new-file hunk leaves the empty base");
    }
    {
        const ReviewFile file = proposal(L"new_nonl.txt", "", "one\ntwo", true);
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error),
              "a new file without a final newline builds");
        check(error.empty(), "a new file without a final newline clears the error");
        check(review.files[0].hunks.size() == 1 &&
                  review.files[0].hunks[0].newLines == raw({"one\n", "two"}),
              "the new file's last line has no terminator");
        check(acceptedText(review.files[0]) == "one\ntwo",
              "the unterminated new file reconstructs");
    }
    {
        const ReviewFile file = proposal(L"empty_new.txt", "", "", true);
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "an empty new file builds");
        check(error.empty(), "an empty new file clears the error");
        check(review.files[0].hunks.empty() && review.added == 0 && review.removed == 0,
              "an empty new file has no hunks or totals");
        check(acceptedText(review.files[0]) == "", "an empty new file reconstructs empty");
    }

    // ---- deleted files -----------------------------------------------------
    {
        ReviewFile file = proposal(L"gone.txt", "one\r\ntwo\r\n", "", false, true);
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "a deleted file builds");
        check(error.empty(), "a deleted file clears the error");
        ReviewFile &out = review.files[0];
        check(!out.isNew && out.isDelete, "the delete flag is preserved");
        check(out.hunks.size() == 1, "a deleted file is one remove hunk");
        const ReviewHunk &h = out.hunks[0];
        check(h.oldStart == 0 && h.oldCount == 2 && h.newStart == 0 && h.newCount == 0,
              "the delete hunk removes from position 0");
        check(h.oldLines == raw({"one\r\n", "two\r\n"}) && h.newLines.empty(),
              "the delete hunk keeps the old raw lines");
        check(review.removed == 2 && review.added == 0,
              "a deleted file counts its lines as removed");
        check(acceptedText(out) == "", "accepting the delete leaves no text");
        out.hunks[0].accepted = false;
        check(acceptedText(out) == "one\r\ntwo\r\n", "rejecting the delete restores the file");
    }
    {
        const ReviewFile file = proposal(L"gone_nonl.txt", "one\r\ntwo", "", false, true);
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error),
              "a delete without a final newline builds");
        check(error.empty(), "a delete without a final newline clears the error");
        check(review.files[0].hunks.size() == 1 &&
                  review.files[0].hunks[0].oldLines == raw({"one\r\n", "two"}),
              "the deleted unterminated tail is stored raw");
        check(acceptedText(review.files[0]) == "", "the unterminated delete is accepted");
    }

    // ---- mixed CRLF/LF -----------------------------------------------------
    {
        const std::string base = "a\r\nb\nc\r\n";
        const std::string proposed = "a\r\nB\nc\r\n";
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({proposal(L"mixed.txt", base, proposed)}, review, &error),
              "a mixed-EOL modification builds");
        check(error.empty(), "a mixed-EOL modification clears the error");
        ReviewFile &out = review.files[0];
        check(out.hunks.size() == 1, "a mixed-EOL modification is one hunk");
        check(out.hunks[0].oldLines == raw({"b\n"}) &&
                  out.hunks[0].newLines == raw({"B\n"}),
              "the changed LF line keeps LF in a CRLF file");
        check(acceptedText(out) == proposed, "mixed-EOL accepted reconstructs the proposal");
        out.hunks[0].accepted = false;
        check(acceptedText(out) == base, "mixed-EOL rejected reconstructs the base");
    }
    {
        const std::string base = "a\r\nb\nc\r\n";
        const std::string proposed = "a\r\nb\r\nc\n";
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({proposal(L"mixed_eol.txt", base, proposed)}, review, &error),
              "a mixed EOL-only change builds");
        check(error.empty(), "a mixed EOL-only change clears the error");
        ReviewFile &out = review.files[0];
        check(out.hunks.size() == 1, "adjacent EOL-only lines make one hunk");
        check(out.hunks[0].oldStart == 1 && out.hunks[0].oldCount == 2 &&
                  out.hunks[0].newStart == 1 && out.hunks[0].newCount == 2,
              "the EOL-only hunk starts after the unchanged first line");
        check(out.hunks[0].oldLines == raw({"b\n", "c\r\n"}) &&
                  out.hunks[0].newLines == raw({"b\r\n", "c\n"}),
              "the EOL-only hunk stores each raw line");
        check(acceptedText(out) == proposed,
              "mixed EOL-only accepted reconstructs the proposal");
        out.hunks[0].accepted = false;
        check(acceptedText(out) == base, "mixed EOL-only rejected reconstructs the base");
    }

    // ---- exhaustive tiny-text property: both round trips always hold --------
    {
        // Every text with 0..3 lines, line contents from {a, b}, each line ending
        // LF or CRLF, and the last line either terminated or not. All pairs must
        // round-trip through all-accepted and all-rejected.
        std::vector<std::string> texts;
        for (int lines = 0; lines <= 3; ++lines) {
            const int masks = 1 << lines;
            const int finalChoices = lines == 0 ? 1 : 2;
            for (int contentMask = 0; contentMask < masks; ++contentMask) {
                for (int eolMask = 0; eolMask < masks; ++eolMask) {
                    for (int finalNewline = 0; finalNewline < finalChoices; ++finalNewline) {
                        std::string text;
                        for (int line = 0; line < lines; ++line) {
                            text += ((contentMask >> line) & 1) ? 'b' : 'a';
                            if (line + 1 < lines || finalNewline) {
                                text += ((eolMask >> line) & 1) ? "\r\n" : "\n";
                            }
                        }
                        texts.push_back(text);
                    }
                }
            }
        }
        check(texts.size() == 169, "the property matrix has the expected number of texts");
        bool allAccepted = true;
        bool allRejected = true;
        bool hunkCounts = true;
        bool totals = true;
        for (const std::string &base : texts) {
            for (const std::string &proposed : texts) {
                EditReview review;
                std::string error;
                if (!buildEditReview({proposal(L"prop.txt", base, proposed)}, review, &error)) {
                    check(false, "the property matrix builds");
                    continue;
                }
                const ReviewFile &out = review.files[0];
                if (acceptedText(out) != proposed) allAccepted = false;
                ReviewFile rejected = out;
                for (ReviewHunk &hunk : rejected.hunks) hunk.accepted = false;
                if (acceptedText(rejected) != base) allRejected = false;
                int added = 0;
                int removed = 0;
                for (const ReviewHunk &hunk : out.hunks) {
                    if (hunk.oldCount != static_cast<int>(hunk.oldLines.size()) ||
                        hunk.newCount != static_cast<int>(hunk.newLines.size()) ||
                        hunk.oldLines == hunk.newLines) {
                        hunkCounts = false;
                    }
                    added += hunk.newCount;
                    removed += hunk.oldCount;
                }
                if (added != review.added || removed != review.removed) totals = false;
            }
        }
        check(allAccepted, "every tiny text pair reconstructs the proposal when accepted");
        check(allRejected, "every tiny text pair reconstructs the base when rejected");
        check(hunkCounts, "every hunk has matching counts and changes something");
        check(totals, "every tiny text pair reports matching totals");
    }

    // ---- binary files are never diffed -------------------------------------
    {
        const std::string base("abc\0def", 7);
        const std::string proposed("xyz\0", 4);
        const ReviewFile file = proposal(L"image.bin", base, proposed, false, false, true);
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "a binary proposal builds");
        check(error.empty(), "a binary proposal clears the error");
        const ReviewFile &out = review.files[0];
        check(out.binary, "the binary marker is preserved");
        check(out.hunks.empty(), "a binary file is not diffed");
        check(review.added == 0 && review.removed == 0,
              "a binary file contributes no line totals");
        check(acceptedText(out) == base,
              "acceptedText leaves a binary file to the caller");
    }
    {
        const ReviewFile file =
            proposal(L"new.bin", "", std::string("\x01\x02", 2), true, false, true);
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "a new binary file builds");
        check(error.empty(), "a new binary file clears the error");
        check(review.files[0].hunks.empty() && review.added == 0 && review.removed == 0,
              "a new binary file has no hunks or totals");
    }

    // ---- totals across files, input hunks ignored, unchanged files kept -----
    {
        std::vector<ReviewFile> input;
        input.push_back(proposal(L"mod.txt", "a\nb\n", "a\nB\n"));
        input.push_back(proposal(L"add.txt", "a\n", "x\na\n"));
        input.push_back(proposal(L"del.txt", "a\nb\n", "a\n"));
        input.push_back(proposal(L"new.txt", "", "n1\nn2\nn3\n", true));
        input.push_back(proposal(L"unchanged.txt", "same\n", "same\n"));
        input.push_back(proposal(L"bin.dat", "a\n", "b\nc\n", false, false, true));
        // Hunks on the input are not trusted: they are ignored and rebuilt.
        input[0].hunks.push_back(ReviewHunk{});
        input[0].hunks[0].accepted = false;

        EditReview review;
        review.files.push_back(proposal(L"sentinel.txt", "x\n", "y\n"));
        review.added = 99;
        review.removed = 98;
        std::string error = "stale";
        check(buildEditReview(input, review, &error), "a mixed batch builds");
        check(error.empty(), "a mixed batch clears the error");
        check(review.files.size() == input.size(), "every proposal keeps its file entry");
        check(review.added == 5, "added totals sum hunk counts across files");
        check(review.removed == 2, "removed totals sum hunk counts across files");
        check(review.files[0].hunks.size() == 1 && review.files[0].hunks[0].accepted,
              "input hunks are ignored and rebuilt accepted");
        check(acceptedText(review.files[0]) == "a\nB\n", "the rebuilt modification applies");
        check(acceptedText(review.files[1]) == "x\na\n", "the added line applies");
        check(acceptedText(review.files[2]) == "a\n", "the deletion applies");
        check(acceptedText(review.files[3]) == "n1\nn2\nn3\n", "the new file applies");
        check(acceptedText(review.files[4]) == "same\n", "the unchanged file stays unchanged");
        check(acceptedText(review.files[5]) == "a\n", "the binary file is left to the caller");
        check(review.files[0].path == L"mod.txt" && review.files[5].path == L"bin.dat",
              "the batch keeps the input order and paths");
    }

    // ---- the wide path is carried through verbatim --------------------------
    {
        const ReviewFile file = proposal(L"src\\\u65e5\u672c\u8a9e.txt", "a\n", "a\nb\n");
        EditReview review;
        std::string error = "stale";
        check(buildEditReview({file}, review, &error), "a non-ASCII path builds");
        check(error.empty(), "a non-ASCII path clears the error");
        check(review.files[0].path == L"src\\\u65e5\u672c\u8a9e.txt",
              "the wide path is preserved verbatim");
    }

    // ---- invalid inputs leave the review untouched --------------------------
    {
        auto expectInvalid = [](const std::vector<ReviewFile> &rawInput, const char *what) {
            EditReview review;
            ReviewFile previous = proposal(L"previous.txt", "old\n", "new\n");
            review.files.push_back(previous);
            review.added = 7;
            review.removed = 5;
            std::string error = "stale";
            const bool ok = buildEditReview(rawInput, review, &error);
            check(!ok, what);
            check(!error.empty() && error != "stale", what);
            check(review.files.size() == 1 && review.files[0].path == L"previous.txt" &&
                      review.added == 7 && review.removed == 5,
                  what);
        };
        expectInvalid({proposal(L"", "a\n", "b\n")}, "an empty path is rejected");
        expectInvalid({proposal(L"dup.txt", "a\n", "b\n"),
                       proposal(L"dup.txt", "c\n", "d\n")},
                      "a duplicate path is rejected");
        expectInvalid({proposal(L"both.txt", "", "", true, true)},
                      "new and delete together are rejected");
        expectInvalid({proposal(L"newbase.txt", "a\n", "b\n", true)},
                      "a new file with base text is rejected");
        expectInvalid({proposal(L"delprop.txt", "a\n", "b\n", false, true)},
                      "a deleted file with proposed text is rejected");
        expectInvalid({proposal(L"ok.txt", "a\n", "b\n"), proposal(L"", "c\n", "d\n")},
                      "a bad file after a good one still rejects the batch");

        {
            EditReview review;
            review.files.push_back(proposal(L"previous.txt", "old\n", "new\n"));
            check(!buildEditReview({proposal(L"", "a\n", "b\n")}, review, nullptr),
                  "a null error pointer is allowed on failure");
            check(review.files.size() == 1 && review.files[0].path == L"previous.txt",
                  "a null error pointer still leaves the review unchanged");
        }
        {
            EditReview review;
            std::string error = "stale";
            check(buildEditReview({proposal(L"gone.bin", "x", "", false, true, true)},
                                  review, &error),
                  "a deleted binary file is valid");
            check(error.empty() && review.files[0].hunks.empty() &&
                      review.files[0].isDelete && review.files[0].binary,
                  "a deleted binary file keeps its flags without hunks");
            check(review.removed == 0, "a deleted binary file is not counted");
        }
    }

    if (failures == 0) {
        std::printf("all edit review tests passed\n");
        return 0;
    }
    std::printf("%d edit review test(s) failed\n", failures);
    return 1;
}
