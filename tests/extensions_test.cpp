// NightCode - extension model tests.
//
// The marketplace is data-only: a manifest, an index and three contribution kinds.
// These checks pin the parts that fail silently in production - a missing
// apiVersion (ClassIsland's market dropped such plugins with no error at all), a
// path that escapes the extension folder, and a broken index entry that would
// otherwise just be missing from the list.
//
// deps: extensions.cpp extensionsview.cpp
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "../src/extensions.hpp"
#include "../src/extensionsview.hpp"
#include "../src/json.hpp"

namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void check(bool condition, const char *what, int line) {
    if (condition) return;
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++g_failures;
}

#define CHECK(cond) check((cond), #cond, __LINE__)

nc::Extension parse(const std::string &json, bool *ok = nullptr, std::wstring *error = nullptr) {
    nc::Extension extension;
    std::wstring failure;
    const bool parsed =
        nc::parseExtension(nc::Json::parse(json), &extension, &failure);
    if (ok) *ok = parsed;
    if (error) *error = failure;
    return extension;
}

void testManifest() {
    // A theme manifest: label and uiTheme both omitted, so the defaults from
    // colorThemeData.ts:683-689 have to apply.
    const std::string themeJson = R"({
        "id": "acme.tokyo-night",
        "displayName": "Tokyo Night",
        "description": "A clean dark theme",
        "version": "1.2.0",
        "apiVersion": "1.0.0",
        "themes": [{ "file": "themes/tokyo-night.json" }]
    })";
    bool ok = false;
    const nc::Extension theme = parse(themeJson, &ok);
    CHECK(ok);
    CHECK(theme.themes.size() == 1);
    CHECK(theme.themes[0].label == "tokyo-night");
    CHECK(theme.themes[0].uiTheme == "vs-dark");
    CHECK(theme.contributesAnything());
    CHECK(!theme.manifestJson.empty());

    // Explicit uiTheme is validated rather than passed through.
    bool badOk = true;
    parse(R"({"id":"a.b","version":"1","apiVersion":"1.0.0",
              "themes":[{"label":"X","uiTheme":"solarized","file":"x.json"}]})",
          &badOk);
    CHECK(!badOk);

    // apiVersion is required, and a newer major is refused with a reason instead of
    // being half-loaded.
    bool missing = true;
    std::wstring error;
    parse(R"({"id":"a.b","version":"1","themes":[{"file":"x.json"}]})", &missing, &error);
    CHECK(!missing);
    CHECK(!error.empty());
    bool tooNew = true;
    parse(R"({"id":"a.b","version":"1","apiVersion":"9.0.0","themes":[{"file":"x.json"}]})",
          &tooNew, &error);
    CHECK(!tooNew);

    // A manifest contributing only something this client does not implement is
    // refused; the reason names the key.
    bool iconsOnly = true;
    parse(R"({"id":"a.b","version":"1","apiVersion":"1.0.0",
              "iconThemes":[{"id":"x","path":"x.json"}]})", &iconsOnly);
    CHECK(!iconsOnly);

    // `..` in a contributed file path would escape the extension folder.
    bool traversal = true;
    parse(R"({"id":"a.b","version":"1","apiVersion":"1.0.0",
              "skills":[{"name":"x","file":"../../evil.md"}]})", &traversal);
    CHECK(!traversal);

    // A language needs a lexer and at least one association.
    bool noLexer = true;
    parse(R"({"id":"a.b","version":"1","apiVersion":"1.0.0",
              "languages":[{"id":"gdscript","extensions":["gd"]}]})", &noLexer);
    CHECK(!noLexer);
    bool noAssoc = true;
    parse(R"({"id":"a.b","version":"1","apiVersion":"1.0.0",
              "languages":[{"id":"gdscript","lexer":"python"}]})", &noAssoc);
    CHECK(!noAssoc);
    bool languageOk = false;
    const nc::Extension language =
        parse(R"({"id":"a.b","version":"1","apiVersion":"1.0.0",
                  "languages":[{"id":"gdscript","displayName":"GDScript","lexer":"python",
                                "extensions":[".GD"],"keywords":["func var"],"lineComment":"#",
                                "lsp":"gdtoolkit-lsp","node":"18"}]})",
              &languageOk);
    CHECK(languageOk);
    CHECK(language.languages.size() == 1);
    CHECK(language.languages[0].extensions.size() == 1);
    CHECK(language.languages[0].extensions[0] == "gd");  // dot stripped, lower cased
    CHECK(language.languages[0].node == "18");
    CHECK(language.languages[0].display == "GDScript");

    // The payload list is the union of the contributed files.
    const std::vector<std::string> files = nc::contributedFiles(language);
    CHECK(files.empty());  // a language carries its keywords inline
    CHECK(nc::contributedFiles(theme).size() == 1);
}

void testIndex() {
    const std::string index = R"({
        "schemaVersion": 1,
        "rawRoot": "https://example.invalid/raw",
        "extensions": [
            { "id": "acme.one", "displayName": "One", "version": "1.0.0",
              "apiVersion": "1.0.0", "path": "extensions/acme.one",
              "themes": [{ "label": "One", "file": "one.json" }] },
            { "id": "acme.broken", "version": "1.0.0" },
            { "id": "acme.three", "displayName": "Three", "version": "1.0.0",
              "apiVersion": "1.0.0",
              "skills": [{ "name": "s", "file": "s.md" }] }
        ]
    })";
    nc::ExtensionIndex parsed;
    CHECK(nc::parseExtensionIndex(index, &parsed));
    CHECK(parsed.schemaVersion == 1);
    CHECK(parsed.rawRoot == "https://example.invalid/raw");
    // The broken entry stays visible with its reason, and the entry with no `path`
    // is rejected rather than silently fetched from nowhere.
    CHECK(parsed.extensions.size() == 3);
    CHECK(!parsed.extensions[1].error.empty());
    CHECK(parsed.extensions[0].sourcePath == "extensions/acme.one");
    CHECK(!parsed.extensions[2].error.empty());

    nc::ExtensionIndex wrongSchema;
    CHECK(!nc::parseExtensionIndex(R"({"schemaVersion":7,"extensions":[]})", &wrongSchema));
    CHECK(!wrongSchema.error.empty());

    nc::ExtensionIndex notJson;
    CHECK(!nc::parseExtensionIndex("nope", &notJson));
}

void testRows() {
    std::vector<nc::Extension> installed;
    nc::Extension one;
    one.id = "acme.one";
    one.displayName = "One";
    one.description = "first";
    one.author = "Acme";
    one.installed = true;
    one.enabled = true;
    installed.push_back(one);

    std::vector<nc::Extension> market;
    nc::Extension two;
    two.id = "acme.two";
    two.displayName = "Two";
    two.description = "second";
    two.fromIndex = true;
    market.push_back(two);
    market.push_back(one);  // also installed: the Marketplace pane must not duplicate it

    // Both panes expanded: an Installed header + row, then a Marketplace header
    // + only the entry that is not installed.
    std::vector<nc::ExtensionRow> rows =
        nc::buildExtensionRows(installed, market, L"", true, true, {});
    CHECK(rows.size() == 4);
    CHECK(rows[0].kind == nc::ExtensionRow::Kind::Section);
    CHECK(rows[0].section == 0);
    CHECK(rows[0].count == 1);
    CHECK(rows[1].kind == nc::ExtensionRow::Kind::Extension);
    CHECK(rows[1].installed);
    CHECK(rows[1].publisher == L"Acme");
    CHECK(rows[2].kind == nc::ExtensionRow::Kind::Section);
    CHECK(rows[2].section == 1);
    CHECK(rows[2].count == 1);
    CHECK(rows[3].kind == nc::ExtensionRow::Kind::Extension);
    CHECK(rows[3].id == L"acme.two");
    CHECK(!rows[3].installed);

    // Collapsed: the headers stay and the rows disappear.
    rows = nc::buildExtensionRows(installed, market, L"", false, false, {});
    CHECK(rows.size() == 2);
    CHECK(rows[0].collapsed);
    CHECK(rows[1].collapsed);

    // A query filters both panes. The installed match is in Installed, the
    // marketplace match is in Marketplace, and an empty pane is not shown.
    rows = nc::buildExtensionRows(installed, market, L"SECOND", true, true, {});
    CHECK(rows.size() == 2);
    CHECK(rows[0].kind == nc::ExtensionRow::Kind::Section);
    CHECK(rows[0].section == 1);
    CHECK(rows[0].count == 1);
    CHECK(rows[1].id == L"acme.two");

    rows = nc::buildExtensionRows(installed, market, L"zzz", true, true, {});
    CHECK(rows.size() == 2);
    CHECK(rows[0].kind == nc::ExtensionRow::Kind::Section);
    CHECK(rows[0].section == 1);
    CHECK(rows[0].count == 0);
    CHECK(rows[1].kind == nc::ExtensionRow::Kind::Message);
    CHECK(rows[1].severity == nc::ExtensionRow::Severity::Info);

    // An empty market says so instead of drawing nothing.
    rows = nc::buildExtensionRows({}, {}, L"", true, true, {});
    CHECK(rows.size() == 4);  // 2 headers + 2 messages
    CHECK(rows[1].kind == nc::ExtensionRow::Kind::Message);
    CHECK(rows[3].kind == nc::ExtensionRow::Kind::Message);

    // A failed fetch is an error message inside the Marketplace pane, never a
    // silently empty list.
    rows = nc::buildExtensionRows({}, {}, L"", true, true, L"offline");
    CHECK(rows.size() == 4);
    CHECK(rows[3].kind == nc::ExtensionRow::Kind::Message);
    CHECK(rows[3].severity == nc::ExtensionRow::Severity::Error);
    CHECK(rows[3].label == L"offline");

    // While the first fetch is in flight the pane says what is happening.
    rows = nc::buildExtensionRows({}, {}, L"", true, true, {}, true);
    CHECK(rows[3].kind == nc::ExtensionRow::Kind::Message);
    CHECK(rows[3].severity == nc::ExtensionRow::Severity::Loading);

    // Local views are one pane, just like VS Code's dedicated @installed /
    // @enabled / @disabled views.
    rows = nc::buildExtensionRows(installed, market, L"@installed", true, true, {});
    CHECK(rows.size() == 2);
    CHECK(rows[0].section == 0);
    CHECK(rows[0].label == L"Installed");
    CHECK(rows[1].installed);

    rows = nc::buildExtensionRows(installed, market, L"@disabled", true, true, {});
    CHECK(rows.size() == 2);
    CHECK(rows[0].count == 0);
    CHECK(rows[1].kind == nc::ExtensionRow::Kind::Message);
}

void testQuery() {
    // @category narrows by contribution kind; @id pins the identity; @sort
    // consumes a value this client does not support instead of turning it into
    // free text.
    nc::ExtensionQuery query = nc::parseExtensionQuery(L"@category:themes acme");
    CHECK(query.categoryMask == nc::kExtensionCategoryThemes);
    CHECK(query.text == L"acme");
    CHECK(query.id.empty());
    CHECK(!query.sortByName);

    query = nc::parseExtensionQuery(L"@id:Acme.One");
    CHECK(query.id == L"acme.one");
    CHECK(query.text.empty());

    query = nc::parseExtensionQuery(L"foo @sort:installs bar");
    CHECK(query.text == L"foo bar");
    CHECK(!query.sortByName);

    query = nc::parseExtensionQuery(L"foo @sort:name");
    CHECK(query.text == L"foo");
    CHECK(query.sortByName);

    nc::Extension themes;
    themes.id = "acme.theme";
    themes.installed = true;
    themes.enabled = true;
    nc::ThemeContribution theme;
    theme.file = "t.json";
    themes.themes.push_back(theme);
    nc::Extension language;
    language.id = "acme.lang";
    language.installed = true;
    language.enabled = true;
    nc::LanguageContribution lang;
    lang.id = "lang";
    language.languages.push_back(lang);

    CHECK(nc::extensionMatchesQuery(themes, nc::parseExtensionQuery(L"@category:themes")));
    CHECK(!nc::extensionMatchesQuery(language, nc::parseExtensionQuery(L"@category:themes")));
    CHECK(nc::extensionMatchesQuery(language, nc::parseExtensionQuery(L"@category:languages")));
    CHECK(nc::extensionMatchesQuery(themes, nc::parseExtensionQuery(L"@installed")));
    CHECK(!nc::extensionMatchesQuery(language, nc::parseExtensionQuery(L"@disabled")));
    themes.enabled = false;
    CHECK(nc::extensionMatchesQuery(themes, nc::parseExtensionQuery(L"@disabled")));
    CHECK(!nc::extensionMatchesQuery(themes, nc::parseExtensionQuery(L"@enabled")));
}

void testDisk() {
    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temp);
    const fs::path root =
        fs::path(temp) / (L"nightcode-ext-test-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(root, ec);

    nc::Extension entry;
    entry.id = "acme.disk";
    entry.displayName = "Disk";
    entry.version = "1.0.0";
    entry.apiVersion = "1.0.0";
    entry.manifestJson = R"({"id":"acme.disk","displayName":"Disk","version":"1.0.0",
                             "apiVersion":"1.0.0",
                             "themes":[{"label":"Disk","uiTheme":"vs-dark","file":"themes/disk.json"}],
                             "skills":[{"name":"s","file":"skills/s.md"}]})";
    nc::ThemeContribution theme;
    theme.label = "Disk";
    theme.uiTheme = "vs-dark";
    theme.file = "themes/disk.json";
    entry.themes.push_back(theme);

    std::vector<nc::ExtensionFile> files = {
        {"themes/disk.json", R"({"name":"Disk","type":"dark","colors":{}})"},
        {"skills/s.md", "do the thing"},
    };
    std::wstring error;
    CHECK(nc::installExtension(entry, files, root.wstring(), &error));
    CHECK(fs::exists(root / L"acme.disk" / L"extension.json"));
    CHECK(fs::exists(root / L"acme.disk" / L"themes" / L"disk.json"));

    std::vector<nc::Extension> installed = nc::scanInstalledExtensions(root.wstring());
    CHECK(installed.size() == 1);
    CHECK(installed[0].id == "acme.disk");
    CHECK(installed[0].installed);
    CHECK(installed[0].enabled);
    CHECK(installed[0].themes.size() == 1);
    CHECK(installed[0].skills.size() == 1);

    // The theme resolves inside the extension folder and the skill text reaches the
    // prompt.
    std::vector<nc::ThemeEntry> themes;
    nc::appendExtensionThemes(installed, &themes);
    CHECK(themes.size() == 1);
    CHECK(fs::exists(fs::path(themes[0].path)));
    const std::string prompt = nc::skillsPrompt(installed);
    CHECK(prompt.find("do the thing") != std::string::npos);
    CHECK(prompt.find("# ") != std::string::npos);

    // Disable is a marker file, so the toggle survives a restart.
    CHECK(nc::setExtensionEnabled(installed[0].folder, false, &error));
    CHECK(!nc::extensionEnabled(installed[0].folder));
    installed = nc::scanInstalledExtensions(root.wstring());
    CHECK(installed.size() == 1);
    CHECK(!installed[0].enabled);
    themes.clear();
    nc::appendExtensionThemes(installed, &themes);
    CHECK(themes.empty());  // a disabled extension contributes nothing
    CHECK(nc::skillsPrompt(installed).empty());
    CHECK(nc::setExtensionEnabled(installed[0].folder, true, &error));

    // Uninstall removes the whole folder.
    CHECK(nc::removeExtension(installed[0].folder, &error));
    CHECK(!fs::exists(root / L"acme.disk"));

    // An interrupted install leaves no half extension behind: the staging folder is
    // renamed only once every file is written.
    nc::ExtensionFile bad = {"../escape.txt", "x"};
    CHECK(!nc::installExtension(entry, {bad}, root.wstring(), &error));
    CHECK(!fs::exists(root / L"acme.disk"));
    CHECK(!fs::exists(root / L"acme.disk.tmp"));

    fs::remove_all(root, ec);
}

// Manifests are UTF-8. "示" is U+793A, whose UTF-8 encoding is the three bytes
// E7 A4 BA. The old widenAscii cast each byte to a wchar_t, turning one character
// into three (the mojibake); widenUtf8 must collapse them back to one.
void testUtf8Names() {
    std::vector<nc::Extension> installed;
    nc::Extension ext;
    ext.id = "test.utf8";
    ext.displayName = "\xE7\xA4\xBA";  // U+793A in UTF-8
    ext.description = "\xE7\xA4\xBA";
    ext.installed = true;
    ext.enabled = true;
    installed.push_back(ext);

    std::vector<nc::ExtensionRow> rows =
        nc::buildExtensionRows(installed, {}, L"", true, true, {});
    bool found = false;
    for (const nc::ExtensionRow &row : rows) {
        if (row.kind != nc::ExtensionRow::Kind::Extension) continue;
        found = true;
        CHECK(row.name == L"\u793A");
        CHECK(row.name.size() == 1);  // one wchar, not three
        CHECK(row.description == L"\u793A");
    }
    CHECK(found);

    // A query must match the decoded name, not the raw bytes.
    std::vector<nc::ExtensionRow> matched =
        nc::buildExtensionRows(installed, {}, L"\u793A", true, true, {});
    bool matchedFound = false;
    for (const nc::ExtensionRow &row : matched) {
        if (row.kind == nc::ExtensionRow::Kind::Extension) matchedFound = true;
    }
    CHECK(matchedFound);
}

}  // namespace

int main() {
    testManifest();
    testIndex();
    testRows();
    testQuery();
    testUtf8Names();
    testDisk();
    if (g_failures == 0) std::printf("extensions_test: all checks passed\n");
    return g_failures == 0 ? 0 : 1;
}
