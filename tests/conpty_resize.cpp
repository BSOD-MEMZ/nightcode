// Does ResizePseudoConsole preserve the buffer on Windows 10?
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#ifndef PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE
#define PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE 0x00020016
#endif
using HPCON = void *;
using CreatePseudoConsoleFn = HRESULT(WINAPI *)(COORD, HANDLE, HANDLE, DWORD, HPCON *);
using ResizePseudoConsoleFn = HRESULT(WINAPI *)(HPCON, COORD);
using ClosePseudoConsoleFn = void(WINAPI *)(HPCON);

int main() {
    HANDLE inputRead = nullptr, inputWrite = nullptr, outputRead = nullptr, outputWrite = nullptr;
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    CreatePipe(&inputRead, &inputWrite, &sa, 0);
    CreatePipe(&outputRead, &outputWrite, &sa, 0);
    SetHandleInformation(inputWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(outputRead, HANDLE_FLAG_INHERIT, 0);

    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    auto createPseudo = reinterpret_cast<CreatePseudoConsoleFn>(
        GetProcAddress(kernel, "CreatePseudoConsole"));
    auto resizePseudo = reinterpret_cast<ResizePseudoConsoleFn>(
        GetProcAddress(kernel, "ResizePseudoConsole"));
    auto closePseudo = reinterpret_cast<ClosePseudoConsoleFn>(
        GetProcAddress(kernel, "ClosePseudoConsole"));
    HPCON console = nullptr;
    createPseudo(COORD{100, 20}, inputRead, outputWrite, 0, &console);

    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = nullptr;
    si.StartupInfo.hStdOutput = outputWrite;
    si.StartupInfo.hStdError = outputWrite;
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<char> storage(size);
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size);
    UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, console,
                              sizeof(console), nullptr, nullptr);
    std::wstring command = L"cmd.exe";
    std::vector<wchar_t> writable(command.begin(), command.end());
    writable.push_back(0);
    PROCESS_INFORMATION pi{};
    CreateProcessW(nullptr, writable.data(), nullptr, nullptr, TRUE,
                   EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(si.lpAttributeList);
    CloseHandle(inputRead);
    CloseHandle(outputWrite);

    std::string received;
    auto pump = [&](int ms) {
        const ULONGLONG start = GetTickCount64();
        while (GetTickCount64() - start < static_cast<ULONGLONG>(ms)) {
            DWORD available = 0;
            if (PeekNamedPipe(outputRead, nullptr, 0, nullptr, &available, nullptr) &&
                available > 0) {
                char buffer[4096];
                DWORD read = 0;
                if (ReadFile(outputRead, buffer, sizeof(buffer) - 1, &read, nullptr) && read) {
                    buffer[read] = 0;
                    received += buffer;
                }
            } else {
                Sleep(20);
            }
        }
    };
    const char *text = "echo one\r";
    DWORD written = 0;
    pump(800);
    WriteFile(inputWrite, text, static_cast<DWORD>(strlen(text)), &written, nullptr);
    pump(1200);
    received += "\n== resizing 100x20 -> 82x20 ==\n";
    resizePseudo(console, COORD{82, 20});
    pump(1500);
    received += "\n== typing after resize ==\n";
    const char *after = "echo two\r";
    WriteFile(inputWrite, after, static_cast<DWORD>(strlen(after)), &written, nullptr);
    pump(1200);
    std::printf("%s\n", received.c_str());
    TerminateProcess(pi.hProcess, 0);
    return 0;
}
