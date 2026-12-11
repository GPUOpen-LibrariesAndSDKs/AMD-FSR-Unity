#pragma once

#include <string>

#include <windows.h>


class DllLoader
{
public:
    static DllLoader& GetInstance(const std::wstring& dllName);

public:
    ~DllLoader() { Release(); }
    FARPROC GetProcAddress(LPCSTR procName);
    bool Load(const wchar_t* path);
    uint32_t Release();

private:
    DllLoader() = default;

    DllLoader(const DllLoader&) = delete;
    DllLoader& operator=(const DllLoader&) = delete;
    DllLoader(const DllLoader&&) = delete;
    DllLoader& operator=(const DllLoader&&) = delete;

private:
    std::wstring m_Path = L"";
    HMODULE m_DLL = NULL;
};