#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits.h>
#include <map>
#include <mutex>
#include <string>

extern "C" uintptr_t So2DllCallWin64(uintptr_t fn, uintptr_t arg);
extern "C" uintptr_t So2DllCreateThreadWin64(uintptr_t createThread, uintptr_t start, uintptr_t param);

__asm__(
    ".text\n"
    ".local So2DllCallWin64\n"
    ".type So2DllCallWin64, @function\n"
    "So2DllCallWin64:\n"
    "    push %rbp\n"
    "    mov %rsp, %rbp\n"
    "    mov %rdi, %rax\n"
    "    mov %rsi, %rcx\n"
    "    and $-16, %rsp\n"
    "    sub $0x20, %rsp\n"
    "    call *%rax\n"
    "    mov %rbp, %rsp\n"
    "    pop %rbp\n"
    "    ret\n"
    ".size So2DllCallWin64, .-So2DllCallWin64\n"
    ".local So2DllCreateThreadWin64\n"
    ".type So2DllCreateThreadWin64, @function\n"
    "So2DllCreateThreadWin64:\n"
    "    push %rbp\n"
    "    mov %rsp, %rbp\n"
    "    mov %rdi, %rax\n"
    "    mov %rsi, %r8\n"
    "    mov %rdx, %r9\n"
    "    xor %ecx, %ecx\n"
    "    xor %edx, %edx\n"
    "    and $-16, %rsp\n"
    "    sub $0x30, %rsp\n"
    "    movq $0, 0x20(%rsp)\n"
    "    movq $0, 0x28(%rsp)\n"
    "    call *%rax\n"
    "    mov %rbp, %rsp\n"
    "    pop %rbp\n"
    "    ret\n"
    ".size So2DllCreateThreadWin64, .-So2DllCreateThreadWin64\n"
);

namespace So2Dll {

namespace Mem {

struct UnicodeString {
    uint16_t Length;
    uint16_t MaximumLength;
    uint32_t Reserved;
    const char16_t *Buffer;
};

struct ListEntry {
    ListEntry *Flink;
    ListEntry *Blink;
};

struct Module {
    uintptr_t BaseAddress;
    uint32_t Size;
    const char *Name;
};

inline constexpr uintptr_t tebPebOffset = 0x60;
inline constexpr uintptr_t pebImageBaseOffset = 0x10;
inline constexpr uintptr_t pebLdrOffset = 0x18;
inline constexpr uintptr_t ldrLoadOrderOffset = 0x10;
inline constexpr uintptr_t entryDllBaseOffset = 0x30;
inline constexpr uintptr_t entrySizeOfImageOffset = 0x40;
inline constexpr uintptr_t entryBaseDllNameOffset = 0x58;

inline uintptr_t ReadPtr(uintptr_t address)
{
    return *reinterpret_cast<const uintptr_t *>(address);
}

inline bool SameName(const UnicodeString *name, const char *ascii)
{
    if (!name || !name->Buffer) {
        return false;
    }

    const std::size_t wideLength = name->Length / sizeof(char16_t);
    const std::size_t asciiLength = std::strlen(ascii);
    if (wideLength != asciiLength) {
        return false;
    }

    for (std::size_t i = 0; i < wideLength; i++) {
        unsigned char left = name->Buffer[i] < 0x80
            ? static_cast<unsigned char>(name->Buffer[i])
            : 0;
        unsigned char right = static_cast<unsigned char>(ascii[i]);
        if (left >= 'A' && left <= 'Z') {
            left = static_cast<unsigned char>(left - 'A' + 'a');
        }
        if (right >= 'A' && right <= 'Z') {
            right = static_cast<unsigned char>(right - 'A' + 'a');
        }
        if (left != right) {
            return false;
        }
    }
    return true;
}

inline uintptr_t GetTeb()
{
    uintptr_t gsBase;
    __asm__ volatile("rdgsbase %0" : "=r"(gsBase));
    if (!gsBase) {
        return 0;
    }

    if (ReadPtr(gsBase + 0x30) == gsBase) {
        return gsBase;
    }

    uintptr_t teb;
    __asm__ volatile("movq %%gs:0x30, %0" : "=r"(teb));
    if (teb && ReadPtr(teb + 0x30) == teb) {
        return teb;
    }

    return 0;
}

inline uintptr_t GetPeb()
{
    const uintptr_t teb = GetTeb();
    if (!teb) {
        return 0;
    }
    return ReadPtr(teb + tebPebOffset);
}

inline uintptr_t GetImageBase()
{
    const uintptr_t peb = GetPeb();
    if (!peb) {
        return 0;
    }
    return ReadPtr(peb + pebImageBaseOffset);
}

inline const Module *GetModule(const char *name)
{
    if (!name || !*name) {
        return nullptr;
    }

    static std::mutex mutex;
    static std::map<std::string, Module> cache;
    std::lock_guard<std::mutex> lock(mutex);

    const auto cached = cache.find(name);
    if (cached != cache.end()) {
        return &cached->second;
    }

    const uintptr_t peb = GetPeb();
    if (!peb) {
        return nullptr;
    }

    const uintptr_t ldr = ReadPtr(peb + pebLdrOffset);
    if (!ldr) {
        return nullptr;
    }

    ListEntry *head = reinterpret_cast<ListEntry *>(ldr + ldrLoadOrderOffset);
    ListEntry *entry = head->Flink;

    for (int guard = 0; entry && entry != head && guard < 4096;
         guard++, entry = entry->Flink) {
        const uintptr_t module = reinterpret_cast<uintptr_t>(entry);
        const UnicodeString *baseName = reinterpret_cast<const UnicodeString *>(
            module + entryBaseDllNameOffset);

        if (!SameName(baseName, name)) {
            continue;
        }

        Module result;
        result.BaseAddress = ReadPtr(module + entryDllBaseOffset);
        result.Size = *reinterpret_cast<const uint32_t *>(
            module + entrySizeOfImageOffset);
        result.Name = name;
        return &(cache[name] = result);
    }

    return nullptr;
}

inline uintptr_t GetModuleBase(const char *name)
{
    const Module *module = GetModule(name);
    return module ? module->BaseAddress : 0;
}

}

namespace Detail {

inline std::string ToWindowsPath(const std::string &path)
{
    if (path.empty() || path[0] != '/') {
        return path;
    }

    char resolved[PATH_MAX];
    std::string absolute = path;
    if (::realpath(path.c_str(), resolved)) {
        absolute = resolved;
    }

    std::string result = "Z:";
    result.reserve(absolute.size() + 2);
    for (char ch : absolute) {
        result.push_back(ch == '/' ? '\\' : ch);
    }
    return result;
}

inline uintptr_t ResolveExport(uintptr_t base, const char *name, int depth = 0)
{
    if (!base || depth > 8) {
        return 0;
    }

    const auto *bytes = reinterpret_cast<const uint8_t *>(base);
    const uint32_t pe = *reinterpret_cast<const uint32_t *>(bytes + 0x3c);
    const uint32_t exportRva =
        *reinterpret_cast<const uint32_t *>(bytes + pe + 0x88);
    const uint32_t exportSize =
        *reinterpret_cast<const uint32_t *>(bytes + pe + 0x8c);

    if (!exportRva || !exportSize) {
        return 0;
    }

    const uint8_t *directory = bytes + exportRva;
    const uint32_t numberOfNames =
        *reinterpret_cast<const uint32_t *>(directory + 24);
    const uint32_t addressOfFunctions =
        *reinterpret_cast<const uint32_t *>(directory + 28);
    const uint32_t addressOfNames =
        *reinterpret_cast<const uint32_t *>(directory + 32);
    const uint32_t addressOfNameOrdinals =
        *reinterpret_cast<const uint32_t *>(directory + 36);

    for (uint32_t i = 0; i < numberOfNames && i < 65536; i++) {
        const uint32_t nameRva = *reinterpret_cast<const uint32_t *>(
            bytes + addressOfNames + i * 4);
        const char *candidate =
            reinterpret_cast<const char *>(bytes + nameRva);

        if (std::strcmp(candidate, name) != 0) {
            continue;
        }

        const uint16_t ordinal = *reinterpret_cast<const uint16_t *>(
            bytes + addressOfNameOrdinals + i * 2);
        const uint32_t functionRva = *reinterpret_cast<const uint32_t *>(
            bytes + addressOfFunctions + ordinal * 4);

        if (functionRva >= exportRva &&
            functionRva < exportRva + exportSize) {
            const char *forwarder =
                reinterpret_cast<const char *>(bytes + functionRva);
            const char *dot = std::strchr(forwarder, '.');
            if (!dot) {
                return 0;
            }

            std::string module(forwarder,
                               static_cast<std::size_t>(dot - forwarder));
            module += ".dll";
            std::string function(dot + 1);

            return ResolveExport(Mem::GetModuleBase(module.c_str()),
                                  function.c_str(), depth + 1);
        }

        return base + functionRva;
    }

    return 0;
}

inline uintptr_t GetLastErrorValue(uintptr_t kernel32, uintptr_t kernelbaseBase)
{
    uintptr_t getLastError = kernelbaseBase
        ? ResolveExport(kernelbaseBase, "GetLastError")
        : 0;
    if (!getLastError) {
        getLastError = ResolveExport(kernel32, "GetLastError");
    }
    if (!getLastError) {
        return 0;
    }
    return So2DllCallWin64(getLastError, 0);
}

}

__attribute__((visibility("default")))
inline bool Inject(const std::string &linuxPath, std::string &error)
{
    if (linuxPath.empty()) {
        error = "empty path";
        return false;
    }

    const std::string windowsPath = Detail::ToWindowsPath(linuxPath);

    const uintptr_t kernel32 = Mem::GetModuleBase("kernel32.dll");
    if (!kernel32) {
        error = "kernel32 not found";
        return false;
    }

    const Mem::Module *kernelbase = Mem::GetModule("kernelbase.dll");
    const uintptr_t kernelbaseBase = kernelbase ? kernelbase->BaseAddress : 0;

    uintptr_t loadLibraryA = kernelbaseBase
        ? Detail::ResolveExport(kernelbaseBase, "LoadLibraryA")
        : 0;
    if (!loadLibraryA) {
        loadLibraryA = Detail::ResolveExport(kernel32, "LoadLibraryA");
    }
    if (!loadLibraryA) {
        error = "LoadLibraryA not found";
        return false;
    }

    const uintptr_t createThread = kernelbaseBase
        ? Detail::ResolveExport(kernelbaseBase, "CreateThread")
        : 0;
    if (!createThread) {
        error = "CreateThread not found";
        return false;
    }

    char *pathCopy = static_cast<char *>(std::malloc(windowsPath.size() + 1));
    if (!pathCopy) {
        error = "malloc failed";
        return false;
    }
    std::memcpy(pathCopy, windowsPath.c_str(), windowsPath.size() + 1);

    const uintptr_t thread = So2DllCreateThreadWin64(
        createThread, loadLibraryA, reinterpret_cast<uintptr_t>(pathCopy));
    if (!thread) {
        const uintptr_t lastError =
            Detail::GetLastErrorValue(kernel32, kernelbaseBase);
        error = "CreateThread failed: " +
                std::to_string(static_cast<unsigned long>(lastError));
        return false;
    }

    return true;
}

}
