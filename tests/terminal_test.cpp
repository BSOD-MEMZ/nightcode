// VT interpreter tests: plain text, wrapping, cursor movement, erase and colour.
#include "../src/terminal.hpp"

#include <cstdio>
#include <string>

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

void feed(nc::VtScreen &screen, const std::string &text) {
    screen.feed(text.data(), text.size());
}

}  // namespace

int main() {
    {
        nc::VtScreen screen(20, 4);
        feed(screen, "hello");
        check(screen.cell(0, 0).codepoint == L'h', "first character lands at 0,0");
        check(screen.cell(0, 4).codepoint == L'o', "characters advance the column");
        check(screen.cursorColumn() == 5, "cursor sits after the text");
    }

    {
        nc::VtScreen screen(5, 3);
        feed(screen, "abcdef");
        check(screen.cell(0, 4).codepoint == L'e', "line wraps after the last column");
        check(screen.cell(1, 0).codepoint == L'f', "wrapped text starts the next row");
    }

    {
        nc::VtScreen screen(10, 3);
        feed(screen, "one\r\ntwo\r\nthree\r\nfour");
        check(screen.cell(0, 0).codepoint == L't', "newline scrolls once the screen is full");
        check(screen.cell(2, 0).codepoint == L'f', "newest line is on the last row");
        check(screen.scrolled(), "scroll flag is raised");
    }

    {
        nc::VtScreen screen(10, 3);
        feed(screen, "abc\x1b[2;3Hxy");
        check(screen.cell(1, 2).codepoint == L'x', "CSI H moves the cursor");
        check(screen.cell(1, 3).codepoint == L'y', "text continues from the new position");
    }

    {
        nc::VtScreen screen(10, 3);
        feed(screen, "abcdef\x1b[2D");
        check(screen.cursorColumn() == 4, "CSI D moves left");
        feed(screen, "X");
        check(screen.cell(0, 4).codepoint == L'X', "overwrite at the moved column");
    }

    {
        nc::VtScreen screen(10, 3);
        feed(screen, "abcdef\x1b[K");
        // The cursor sits at column 6 after "abcdef", so K clears from there on.
        check(screen.cell(0, 5).codepoint == L'f', "CSI K keeps text before the cursor");
        check(screen.cell(0, 6).codepoint == L' ', "CSI K erases from the cursor to the end");
    }

    {
        nc::VtScreen screen(10, 3);
        feed(screen, "abc\x1b[2J");
        check(screen.cell(0, 0).codepoint == L' ', "CSI 2J clears the screen");
    }

    {
        nc::VtScreen screen(10, 3);
        feed(screen, "\x1b[31mR\x1b[0mN");
        check(screen.cell(0, 0).foreground == 1, "SGR 31 sets red foreground");
        check(screen.cell(0, 0).codepoint == L'R', "coloured text still lands");
        check(screen.cell(0, 1).foreground == 16, "SGR 0 restores the default colour");
    }

    {
        nc::VtScreen screen(10, 3);
        feed(screen, "\x1b[1;4mB\x1b[22;24m");
        check(screen.cell(0, 0).bold, "SGR 1 sets bold");
        check(screen.cell(0, 0).underline, "SGR 4 sets underline");
        feed(screen, "C");
        check(!screen.cell(0, 1).bold, "SGR 22 clears bold");
    }

    {
        nc::VtScreen screen(10, 3);
        feed(screen, "\x1b[38;5;196mX");
        check(screen.cell(0, 0).foreground == 196, "256-colour index is stored");
        feed(screen, "\x1b[38;2;10;20;30mY");
        check(screen.cell(0, 1).fgTrue, "truecolour flag is set");
        check(screen.cell(0, 1).trueFg == 0x0A141E, "truecolour value is packed as RGB");
    }

    {
        // Escapes must never leak onto the screen as text.
        nc::VtScreen screen(20, 3);
        // Note: "\x07c" would parse as the single hex escape 0x7C, so the BEL and
        // the following "c" are written as separate literals.
        feed(screen, "a\x1b[?25lb\x1b]0;title\x07" "c");
        check(screen.cell(0, 0).codepoint == L'a', "plain text before escapes survives");
        check(screen.cell(0, 1).codepoint == L'b', "private-mode escape is swallowed");
        if (screen.cell(0, 2).codepoint != L'c') {
            std::printf("  row0:");
            for (int c = 0; c < 8; ++c) std::printf(" %04X", screen.cell(0, c).codepoint);
            std::printf("  cursorCol=%d visible=%d\n", screen.cursorColumn(),
                        screen.cursorVisible() ? 1 : 0);
        }
        check(screen.cell(0, 2).codepoint == L'c', "OSC title is swallowed");
        check(!screen.cursorVisible(), "CSI ?25l hides the cursor");
    }

    {
        // Multi-byte UTF-8, delivered split across reads.
        nc::VtScreen screen(10, 2);
        const std::string text = "\xE4\xBD\xA0\xE5\xA5\xBD";  // 你好
        screen.feed(text.data(), 2);
        check(screen.cell(0, 0).codepoint == L' ', "partial UTF-8 is buffered, not printed");
        screen.feed(text.data() + 2, text.size() - 2);
        check(screen.cell(0, 0).codepoint == 0x4F60, "first character decodes after the rest arrives");
        check(screen.cell(0, 1).codepoint == 0x597D, "second character decodes");
    }

    {
        nc::VtScreen screen(10, 2);
        feed(screen, "\b\b");
        check(screen.cursorColumn() == 0, "backspace stops at column 0");
        feed(screen, "ab\tc");
        check(screen.cell(0, 8).codepoint == L'c', "tab advances to the next 8-column stop");
    }

    // ---- DECSC / DECRC (ESC 7 / ESC 8) ----------------------------------
    {
        nc::VtScreen saved(10, 2);
        // ESC 7 / ESC 8 must be written as separate literals, otherwise the
        // hex escape swallows the "7"/"8" digit.
        feed(saved, "ab\x1b" "7" "cd\x1b" "8X");
        check(saved.cell(0, 0).codepoint == L'a', "DECSC keeps text before the save");
        check(saved.cell(0, 2).codepoint == L'X', "DECRC restores the saved cursor");
        check(saved.cursorColumn() == 3, "text after DECRC advances from the saved column");
    }

    // ---- cooked-read erase workaround (Windows 10 ConPTY) ----------------
    {
        // The relative form conhost emits at a later prompt: CR SP CR.
        nc::VtScreen screen(20, 4);
        feed(screen, "P> a");
        check(screen.cursorColumn() == 4, "caret sits after the typed character");
        screen.armCookedErase();
        feed(screen, "\r \r");
        check(screen.cell(0, 0).codepoint == L'P', "the origin cell is restored");
        check(screen.cell(0, 3).codepoint == L' ', "the typed character is erased");
        check(screen.cursorRow() == 0 && screen.cursorColumn() == 3,
              "the caret stays where the erased character was");
        check(!screen.cookedEraseArmed(), "a completed rewrite disarms the guess");
        feed(screen, "Z");
        check(screen.lineText(0) == L"P> Z", "the next echo lands after the prompt");
        check(screen.cursorColumn() == 4, "the echo advances the caret");
    }

    {
        // The absolute form used for the first prompt: ESC[?25l ESC[H SP ESC[H ESC[?25h.
        nc::VtScreen screen(20, 4);
        feed(screen, "M\r\n\r\n\r\nP>a");
        check(screen.cursorRow() == 3 && screen.cursorColumn() == 3,
              "prompt and typed character are on row 3");
        screen.armCookedErase();
        feed(screen, "\x1b[?25l\x1b[H \x1b[H\x1b[?25h");
        check(screen.cell(0, 0).codepoint == L'M',
              "the banner character the redraw overwrote is restored");
        check(screen.lineText(3) == L"P>", "the typed character is erased on its own row");
        check(screen.cursorRow() == 3 && screen.cursorColumn() == 2,
              "the caret is back on the prompt row");
        check(screen.cursorVisible(), "the DECTCEM show is honoured");
        feed(screen, "Z");
        check(screen.lineText(3) == L"P>Z", "the echo lands on the prompt row");
    }

    {
        // Without an armed backspace the sequences keep their literal meaning,
        // so characters are not eaten by a spinner that blanks column 0.
        nc::VtScreen screen(20, 4);
        feed(screen, "ABCDE");
        feed(screen, "\r \rX");
        check(screen.lineText(0) == L"XBCDE", "CR SP CR is literal without an armed backspace");
    }

    {
        // A normal destructive-backspace echo on a longer line still works.
        nc::VtScreen screen(20, 4);
        feed(screen, "P> ab");
        screen.armCookedErase();
        feed(screen, "\b \b");
        check(screen.lineText(0) == L"P> a", "ordinary backspace echo still erases one cell");
    }

    // ---- scrollback ------------------------------------------------------
    {
        nc::VtScreen screen(10, 3);
        feed(screen, "one\r\ntwo\r\nthree\r\nfour");
        check(screen.scrollbackLines() == 1, "scrolling keeps the first line in history");
        check(screen.lineText(0) == L"one", "history line 0 is the oldest scrolled line");
        check(screen.scrolledLines() == 1, "the scroll count matches the lines pushed out");
        screen.clearScrollFlag();
        check(screen.scrolledLines() == 0, "clearScrollFlag resets the scroll count");
        check(screen.lineText(1) == L"two", "line 1 is the first visible row after history");
        check(screen.totalLines() == 4, "totalLines includes history and the visible grid");
        check(screen.lineCell(0, 0).codepoint == L'o', "lineCell reads history cells");
    }

    {
        nc::VtScreen screen(10, 2);
        screen.setScrollbackLimit(2);
        feed(screen, "a\r\nb\r\nc\r\nd\r\ne");
        check(screen.scrollbackLines() <= 2, "scrollback honours the configured limit");
        check(screen.lineText(screen.scrollbackLines() - 1) == L"c",
              "the newest history line survives the limit");
    }

    {
        // Resizing the grid keeps history; the extra columns are blanks.
        nc::VtScreen screen(10, 2);
        feed(screen, "a\r\nb\r\nc\r\nd");
        const int history = screen.scrollbackLines();
        screen.resize(20, 4);
        check(history > 0, "history exists before the resize");
        check(screen.scrollbackLines() == history, "resize keeps every history line");
        check(screen.lineText(0) == L"a", "history text survives a wider grid");
        check(screen.cell(0, 0).codepoint == L'c', "visible text survives the resize");
    }

    // ---- OSC window title ------------------------------------------------
    {
        nc::VtScreen screen(10, 2);
        feed(screen, "\x1b]0;my title\x07");
        check(screen.title() == L"my title", "OSC 0 sets the window title");
        check(screen.titleChanged(), "a title change is reported to the UI");
        screen.clearTitleChanged();
        feed(screen, "\x1b]2;another\x1b\\");
        check(screen.title() == L"another", "OSC 2 with ST sets the title too");
        check(screen.titleChanged(), "the second title change is reported");
    }

    if (failures == 0) {
        std::printf("all terminal tests passed\n");
        return 0;
    }
    std::printf("%d terminal test(s) failed\n", failures);
    return 1;
}
