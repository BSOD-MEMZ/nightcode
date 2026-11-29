// ConPTY smoke probe: spawn cmd.exe, write "echo hi", print what comes back.
// Build: see tests/run.ps1 pattern; run manually.
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#ifndef PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE
#define PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE 0x00020016
#endif

using HPCON = void *;
using CreatePseudoConsoleFn = HRESULT(WINAPI *)(COORD, HANDLE, HANDLE, DWORD, HPCON *);
using ClosePseudoConsoleFn = void(WINAPI *)(HPCON);

static void run(int mode) {
    HANDLE inputRead = nullptr, inputWrite = nullptr, outputRead = nullptr, outputWrite = nullptr;
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    CreatePipe(&inputRead, &inputWrite, &sa, 0);
    CreatePipe(&outputRead, &outputWrite, &sa, 0);
    SetHandleInformation(inputWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(outputRead, HANDLE_FLAG_INHERIT, 0);

    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    auto createPseudo = reinterpret_cast<CreatePseudoConsoleFn>(
        GetProcAddress(kernel, "CreatePseudoConsole"));
    auto closePseudo = reinterpret_cast<ClosePseudoConsoleFn>(
        GetProcAddress(kernel, "ClosePseudoConsole"));
    HPCON console = nullptr;
    const HRESULT hr = createPseudo(COORD{100, 30}, inputRead, outputWrite, 0, &console);
    std::printf("mode=%d CreatePseudoConsole hr=0x%08lX\n", mode,
                static_cast<unsigned long>(hr));
    if (FAILED(hr)) return;

    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si);
    if (mode == 1) {
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = inputRead;
        si.StartupInfo.hStdOutput = outputWrite;
        si.StartupInfo.hStdError = outputWrite;
    } else if (mode == 2) {
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = nullptr;
        si.StartupInfo.hStdOutput = outputWrite;
        si.StartupInfo.hStdError = outputWrite;
    } else if (mode == 3) {
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        si.StartupInfo.hStdOutput = outputWrite;
        si.StartupInfo.hStdError = outputWrite;
    }
    SIZE_T attributeSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeSize);
    std::vector<char> storage(attributeSize);
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &attributeSize);
    const BOOL updated = UpdateProcThreadAttribute(si.lpAttributeList, 0,
                                                   PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                                                   console, sizeof(console), nullptr, nullptr);
    std::printf("UpdateProcThreadAttribute ok=%d err=%lu size=%zu attrlist=%p\n",
                updated ? 1 : 0, GetLastError(), attributeSize,
                static_cast<void *>(si.lpAttributeList));

    std::wstring command = L"cmd.exe";
    std::vector<wchar_t> writable(command.begin(), command.end());
    writable.push_back(L'\0');
    PROCESS_INFORMATION pi{};
    const BOOL ok = CreateProcessW(nullptr, writable.data(), nullptr, nullptr, TRUE,
                                   EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
                                   &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(si.lpAttributeList);
    std::printf("CreateProcess ok=%d\n", ok ? 1 : 0);
    if (!ok) return;
    CloseHandle(inputRead);
    CloseHandle(outputWrite);

    std::string received;
    const ULONGLONG start = GetTickCount64();
    bool wrote = false;
    while (GetTickCount64() - start < 4000) {
        if (!wrote && GetTickCount64() - start > 600) {
            const char *text = "echo probe-ok\r";
            DWORD written = 0;
            const BOOL w = WriteFile(inputWrite, text, static_cast<DWORD>(strlen(text)), &written,
                                     nullptr);
            std::printf("WriteFile ok=%d bytes=%lu err=%lu\n", w ? 1 : 0, written, GetLastError());
            wrote = true;
        }
        DWORD available = 0;
        if (PeekNamedPipe(outputRead, nullptr, 0, nullptr, &available, nullptr) && available > 0) {
            char buffer[4096];
            DWORD read = 0;
            if (ReadFile(outputRead, buffer, sizeof(buffer) - 1, &read, nullptr) && read > 0) {
                buffer[read] = 0;
                received += buffer;
            }
        } else {
            Sleep(30);
        }
    }
    std::printf("received %zu bytes:\n---\n%s\n---\n", received.size(), received.c_str());
    if (pi.hProcess) {
        TerminateProcess(pi.hProcess, 0);
        CloseHandle(pi.hProcess);
    }
    if (pi.hThread) CloseHandle(pi.hThread);
    CloseHandle(inputWrite);
    CloseHandle(outputRead);
    closePseudo(console);
}

int main() {
    run(1);
    run(2);
    run(3);
    return 0;
}
