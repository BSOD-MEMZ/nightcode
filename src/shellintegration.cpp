#include "shellintegration.hpp"

#include <windows.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

namespace nc {
namespace {

// Adapted from Microsoft's VS Code shellIntegration.ps1 (MIT License). The
// sequence names are the public OSC 633 protocol; the state is deliberately
// namespaced so a user's own VS Code profile integration can coexist.
const char kPowerShellScript[] = R"NCS(# ---------------------------------------------------------------------------------------------
#   NightCode terminal shell integration for PowerShell.
#   Adapted from Microsoft's VS Code shellIntegration.ps1 (MIT License).
#   It emits OSC 633 prompt/command markers and the current working directory.
# ---------------------------------------------------------------------------------------------

# Prevent installing more than once per session
if ((Test-Path variable:global:__NightCodeState) -and $null -ne $Global:__NightCodeState.OriginalPrompt) {
    return
}

# Disable shell integration when the language mode is restricted
if ($ExecutionContext.SessionState.LanguageMode -ne "FullLanguage") {
    return
}

$Global:__NightCodeState = @{
    OriginalPrompt                = $function:Prompt
    LastHistoryId                 = -1
    IsInExecution                 = $false
    HasPSReadLine                 = $false
    OriginalPSConsoleHostReadLine = $null
}

function Global:__NightCode-Escape-Value([string]$value) {
    [regex]::Replace($value, "[$([char]0x00)-$([char]0x1f)\\\n;]", { param($match)
            -Join (
                [System.Text.Encoding]::UTF8.GetBytes($match.Value) | ForEach-Object { '\x{0:x2}' -f $_ }
            )
        })
}

function Global:Prompt() {
    $FakeCode = [int]!$global:?
    Set-StrictMode -Off
    $LastHistoryEntry = Get-History -Count 1
    $Result = ""
    if ($Global:__NightCodeState.LastHistoryId -ne -1 -and ($Global:__NightCodeState.HasPSReadLine -eq $false -or $Global:__NightCodeState.IsInExecution -eq $true)) {
        $Global:__NightCodeState.IsInExecution = $false
        if ($LastHistoryEntry.Id -eq $Global:__NightCodeState.LastHistoryId) {
            $Result += "$([char]0x1b)]633;D`a"
        }
        else {
            $Result += "$([char]0x1b)]633;D;$FakeCode`a"
        }
    }

    $Result += "$([char]0x1b)]633;A`a"
    if ($pwd.Provider.Name -eq 'FileSystem') {
        $Result += "$([char]0x1b)]633;P;Cwd=$(__NightCode-Escape-Value $pwd.ProviderPath)`a"
    }

    # Restore $? before invoking the user's prompt (some prompts inspect it).
    if ($FakeCode -ne 0) {
        Write-Error "failure" -ea ignore
    }
    $OriginalPrompt = ""
    $OriginalPrompt += $Global:__NightCodeState.OriginalPrompt.Invoke()
    $Result += $OriginalPrompt
    $Result += "$([char]0x1b)]633;B`a"
    $Global:__NightCodeState.LastHistoryId = $LastHistoryEntry.Id
    return $Result
}

# PSReadLine is autoloaded in an interactive PowerShell, but this script runs
# before the first prompt read. Import it explicitly so the command line can be
# reported exactly and the "command running" transition has a hook.
if (-not (Get-Module -Name PSReadLine)) {
    Import-Module PSReadLine -ErrorAction SilentlyContinue
}
if (Get-Module -Name PSReadLine) {
    $OriginalReadLine = $function:PSConsoleHostReadLine
    if ($null -ne $OriginalReadLine) {
        $Global:__NightCodeState.HasPSReadLine = $true
        $Global:__NightCodeState.OriginalPSConsoleHostReadLine = $OriginalReadLine
        function Global:PSConsoleHostReadLine {
            $CommandLine = $Global:__NightCodeState.OriginalPSConsoleHostReadLine.Invoke()
            $Global:__NightCodeState.IsInExecution = $true
            $Result = "$([char]0x1b)]633;E;$((__NightCode-Escape-Value $CommandLine))`a"
            $Result += "$([char]0x1b)]633;C`a"
            $Host.UI.Write($Result)
            return $CommandLine
        }
    }
}

[Console]::Write("$([char]0x1b)]633;P;IsWindows=$true`a")
if ($Global:__NightCodeState.HasPSReadLine) {
    [Console]::Write("$([char]0x1b)]633;P;HasRichCommandDetection=True`a")
}
)NCS";

std::wstring dataDirectory() {
    wchar_t value[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", value, MAX_PATH) > 0) return value;
    if (GetEnvironmentVariableW(L"APPDATA", value, MAX_PATH) > 0) return value;
    if (GetTempPathW(MAX_PATH, value) > 0) return value;
    return {};
}

std::wstring writeScript(const std::wstring &directory, const wchar_t *name,
                         const char *content) {
    if (directory.empty()) return {};
    const std::filesystem::path folder =
        std::filesystem::path(directory) / L"NightCode" / L"shell";
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    if (error) return {};
    const std::filesystem::path path = folder / name;

    std::ifstream input(path, std::ios::binary);
    std::string existing((std::istreambuf_iterator<char>(input)),
                         std::istreambuf_iterator<char>());
    if (!input.bad() && existing == content) return path.wstring();

    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) return {};
    output.write(content, static_cast<std::streamsize>(std::strlen(content)));
    if (!output) return {};
    output.close();
    return path.wstring();
}

}  // namespace

const std::wstring &ensurePowerShellIntegrationScript() {
    static const std::wstring path =
        writeScript(dataDirectory(), L"NightCodeShellIntegration.ps1", kPowerShellScript);
    return path;
}

}  // namespace nc
