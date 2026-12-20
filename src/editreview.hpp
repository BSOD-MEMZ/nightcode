// NightCode - AI edit review model.
//
// Models a set of proposed file edits before anything is written: each file is
// diffed against its current text and the changes become hunks the UI can accept
// or reject one at a time. Pure data and string handling - no Win32, no file
// system, no I/O.
//
// Lines and line endings
// ----------------------
// A "line" here is the raw slice of the text up to and including its terminating
// "\n" (so a CRLF line ends with "\r\n"), or the final slice with no terminator
// when the text does not end with a newline. A trailing newline does not create
// an extra empty line, matching nc::splitLines() and how editors count lines.
// Hunk lines are stored in this raw form. acceptedText() copies unchanged base
// lines verbatim and emits a hunk's newLines or oldLines verbatim, so CRLF, LF,
// mixed endings and a missing final newline survive exactly.
//
// Hunk shape
// ----------
// buildEditReview() asks nc::diffLines() (line contents without EOLs) for the
// alignment, then groups consecutive changed diff rows into one hunk with no
// context lines. A diff row whose content lines are equal but whose raw lines
// differ (line ending, or a final newline added/removed) also counts as changed:
// without that, accepting every hunk could not reproduce proposedText exactly.
// Each hunk therefore holds only the lines that differ: oldLines are the base
// lines covered by the hunk and newLines are the proposed lines standing in
// their place.
//
// Line numbers are 0-based indexes, like DiffRow. When oldCount is 0, oldStart is
// the base line before which the new lines are inserted; when newCount is 0,
// newStart is the proposed line before which the base lines were removed.
// Adjacent changed rows always form a single hunk; an unchanged raw line
// between them separates hunks.
#pragma once

#include <string>
#include <vector>

namespace nc {

struct ReviewHunk {
    int oldStart = 0;  // 0-based base line index (insertion point when oldCount == 0)
    int oldCount = 0;  // base lines replaced or removed by this hunk
    int newStart = 0;  // 0-based proposed line index (insertion point when newCount == 0)
    int newCount = 0;  // proposed lines replacing or added by this hunk
    // Raw lines including their terminators ("\n" or "\r\n"); the final line of
    // a file may have no terminator. Hunks built here always satisfy
    // oldCount == oldLines.size() and newCount == newLines.size().
    std::vector<std::string> oldLines;
    std::vector<std::string> newLines;
    // Review decision. buildEditReview() starts every hunk accepted; the caller
    // flips this per hunk and calls acceptedText() to see the resulting file.
    bool accepted = true;
};

struct ReviewFile {
    std::wstring path;         // as supplied: not normalised or resolved
    std::string baseText;      // current contents; empty for a new file
    std::string proposedText;  // proposed contents; empty for a deleted file
    bool isNew = false;        // file does not exist yet
    bool isDelete = false;     // file should be removed
    bool binary = false;       // caller-supplied marker: never diffed
    // Whole-file decision for isNew / isDelete / binary proposals (the ones with
    // no per-hunk review). Modified text files use their hunks instead.
    bool accepted = true;
    // Filled by buildEditReview(). For binary files this is always empty and the
    // caller decides the whole file at once.
    std::vector<ReviewHunk> hunks;
};

struct EditReview {
    std::vector<ReviewFile> files;  // one entry per proposal, including unchanged ones
    int added = 0;                  // sum of hunk newCount: added lines in the proposal
    int removed = 0;                // sum of hunk oldCount
};

// Builds `out` from `rawProposals`. Only path, baseText, proposedText, isNew,
// isDelete and binary are read from each proposal; any hunks already present in
// the input are ignored and rebuilt from scratch. Every built hunk starts
// accepted. Unchanged files are kept with no hunks. Binary files are not diffed
// (no hunks, no added/removed contribution), so the caller must decide them at
// file level using baseText/proposedText.
//
// Validation, all checked before `out` is touched: a path must be non-empty and
// unique, isNew and isDelete cannot both be set, isNew requires an empty
// baseText, and isDelete requires an empty proposedText. On success the function
// returns true, replaces `out`, and clears *error. On failure it returns false,
// sets *error (when non-null) to a diagnostic naming the file's 0-based position,
// and leaves `out` unchanged.
bool buildEditReview(const std::vector<ReviewFile> &rawProposals, EditReview &out,
                     std::string *error = nullptr);

// Rebuilds the file's text from baseText and the current hunk decisions:
// unchanged base lines are copied as-is, each accepted hunk contributes its
// newLines and each rejected hunk contributes its oldLines. Hunks are expected
// in base order with the oldStart/oldCount values buildEditReview() produced;
// positions outside the base are clamped rather than read out of bounds. With
// all hunks accepted this returns proposedText; with all hunks rejected (or with
// no hunks) it returns baseText. Binary files return baseText because the caller
// owns the file-level decision.
std::string acceptedText(const ReviewFile &file);

}  // namespace nc
