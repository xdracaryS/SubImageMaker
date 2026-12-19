#pragma once
#include <filesystem>
#include <string>
#include <vector>

struct FileFilter
{
	const wchar_t* name;
	const wchar_t* spec; // ör. L"*.png;*.tga"
};

std::vector<std::filesystem::path> OpenFilesDialog(void* owner, const std::vector<FileFilter>& filters, bool multi, const wchar_t* title);
std::filesystem::path SaveFileDialog(void* owner, const std::vector<FileFilter>& filters, const wchar_t* defExt, const std::wstring& defName, const wchar_t* title);
std::filesystem::path PickFolderDialog(void* owner, const wchar_t* title);
