#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <string>

#include "explorerops.hpp"

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        ++failures;
        std::printf("FAIL %s\n", what);
    } else {
        std::printf("ok   %s\n", what);
    }
}

}  // namespace

int main() {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / L"nightcode-explorerops-test";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root, ec);
    const std::wstring rootText = root.wstring();

    std::wstring normalized;
    check(nc::validateExplorerName(L"", rootText, {}, &normalized) ==
              nc::ExplorerNameStatus::Empty,
          "empty name is rejected");
    check(nc::validateExplorerName(L"   ", rootText, {}, &normalized) ==
              nc::ExplorerNameStatus::Empty,
          "whitespace name is rejected");
    check(nc::validateExplorerName(L"/abs.txt", rootText, {}, &normalized) ==
              nc::ExplorerNameStatus::StartsWithSlash,
          "absolute name is rejected");
    check(nc::validateExplorerName(L"bad:name.txt", rootText, {}, &normalized) ==
              nc::ExplorerNameStatus::Invalid,
          "invalid character is rejected");
    check(nc::validateExplorerName(L"CON", rootText, {}, &normalized) ==
              nc::ExplorerNameStatus::Invalid,
          "reserved device name is rejected");
    check(nc::validateExplorerName(L"normal.txt", rootText, {}, &normalized) ==
              nc::ExplorerNameStatus::Ok,
          "normal name is accepted");

    std::wstring path;
    std::wstring error;
    check(nc::createExplorerItem(rootText, L"hello.txt", false, path, error),
          "new file is created");
    check(std::filesystem::is_regular_file(path, ec), "new file exists on disk");
    check(nc::validateExplorerName(L"hello.txt", rootText, {}) ==
              nc::ExplorerNameStatus::Exists,
          "existing file is rejected");
    check(!nc::createExplorerItem(rootText, L"hello.txt", false, path, error),
          "creating an existing file fails");

    std::wstring folderPath;
    check(nc::createExplorerItem(rootText, L"sub\\deep", true, folderPath, error),
          "nested folder is created");
    check(std::filesystem::is_directory(folderPath, ec), "nested folder exists on disk");
    check(nc::createExplorerItem(rootText, L"sub\\deep\\nested.txt", false, path, error),
          "nested file is created");
    check(std::filesystem::is_regular_file(path, ec), "nested file exists on disk");

    std::wstring renamed;
    check(nc::renameExplorerItem(folderPath + L"\\nested.txt", L"renamed.txt", renamed, error),
          "file is renamed");
    check(std::filesystem::is_regular_file(renamed, ec), "renamed file exists");
    check(!std::filesystem::exists(folderPath + L"\\nested.txt", ec), "old name is gone");
    check(nc::renameExplorerItem(folderPath + L"\\renamed.txt", L"renamed.txt", renamed, error),
          "rename to the same name succeeds");
    check(!nc::renameExplorerItem(folderPath + L"\\renamed.txt", L"../escape.txt", renamed, error),
          "rename with .. is refused");

    check(nc::deleteExplorerItem(renamed, error), "file is deleted");
    check(!std::filesystem::exists(renamed, ec), "deleted file is gone");
    check(nc::deleteExplorerItem(folderPath, error), "folder tree is deleted");
    check(!std::filesystem::exists(folderPath, ec), "deleted folder is gone");

    std::filesystem::remove_all(root, ec);
    if (failures == 0) {
        std::printf("explorerops: all checks passed\n");
        return 0;
    }
    std::printf("explorerops: %d checks failed\n", failures);
    return 1;
}
