// NightCode - shell integration scripts.
//
// PowerShell sessions are started with a small script that emits the same
// OSC 633 sequences VS Code's shell integration uses (prompt start/end, command
// line, execution start/finish, cwd). The script is written under
// %LOCALAPPDATA%\NightCode\shell; it is data, not an in-process helper.
#pragma once

#include <string>

namespace nc {

// Writes the PowerShell integration script if it is missing or stale and
// returns its absolute path. Empty when no writable data directory exists.
const std::wstring &ensurePowerShellIntegrationScript();

}  // namespace nc
