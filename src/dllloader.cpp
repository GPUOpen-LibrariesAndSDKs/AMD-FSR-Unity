#include "dllloader.h"

#include <memory>
#include <mutex>
#include <unordered_map>

#include "fsrunityplugin.h"


std::wstring GetCurrentDllPath()
{
    HMODULE hModule = NULL;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&GetCurrentDllPath), &hModule)) {
        wchar_t szPath[MAX_PATH] = {};
        if (GetModuleFileNameW(hModule, szPath, MAX_PATH) > 0) {
            std::wstring fullPath = szPath;
            size_t pos = fullPath.find_last_of(L'\\');
            if (pos != std::wstring::npos) {
                return fullPath.substr(0, pos + 1);
            }
        }
    }
    return L"";
}

DllLoader& DllLoader::GetInstance(const std::wstring& dllName)
{
    static std::unordered_map<std::wstring, std::unique_ptr<DllLoader>> dllMap;
    static std::mutex criticalSection;
    std::lock_guard<std::mutex> lock(criticalSection);
    if (dllMap.find(dllName) == dllMap.end()) {
        dllMap[dllName].reset(new DllLoader);
        std::wstring path = GetCurrentDllPath() + dllName;
        bool res = dllMap[dllName]->Load(path.c_str());
        if (!res) {
            FSR_ERROR("Failed to load dll");
        }
    }
    return *dllMap[dllName];
}

FARPROC DllLoader::GetProcAddress(LPCSTR procName)
{
    return ::GetProcAddress(m_DLL, procName);
}

bool DllLoader::Load(const wchar_t* path)
{
    bool result = false;
    if (path != nullptr && wcscmp(m_Path.c_str(), path) != 0) {
        Release();
        m_Path = path;
        if (!GetModuleHandleExW(0, path, &m_DLL)) {
            m_DLL = LoadLibraryExW(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        }
        if (!m_DLL) {
            FSR_ERROR("LoadLibraryExW failed");
        }
        result = m_DLL != NULL;
    }
    return result;
}

uint32_t DllLoader::Release()
{
    BOOL result = -1;
    if (m_DLL) {
        result = FreeLibrary(m_DLL);
        if (!result) {
            DWORD error = GetLastError();
            FSR_ERROR("DLL release failed");
            return error;
        }
        m_DLL = NULL;
    }
    return result;
}