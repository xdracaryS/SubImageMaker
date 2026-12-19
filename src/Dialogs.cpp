#include "Dialogs.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shobjidl.h>

namespace
{
	template <class T>
	struct ComPtr
	{
		T* p = nullptr;
		~ComPtr() { if (p) p->Release(); }
		T** operator&() { return &p; }
		T* operator->() { return p; }
	};

	void ApplyFilters(IFileDialog* dlg, const std::vector<FileFilter>& filters)
	{
		std::vector<COMDLG_FILTERSPEC> specs;
		for (auto& f : filters)
			specs.push_back({ f.name, f.spec });
		if (!specs.empty())
			dlg->SetFileTypes(UINT(specs.size()), specs.data());
	}

	std::filesystem::path ItemPath(IShellItem* item)
	{
		PWSTR s = nullptr;
		std::filesystem::path p;
		if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &s)) && s)
		{
			p = s;
			CoTaskMemFree(s);
		}
		return p;
	}
}

std::vector<std::filesystem::path> OpenFilesDialog(void* owner, const std::vector<FileFilter>& filters, bool multi, const wchar_t* title)
{
	std::vector<std::filesystem::path> out;
	ComPtr<IFileOpenDialog> dlg;
	if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
		return out;
	DWORD opts = 0;
	dlg->GetOptions(&opts);
	dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | (multi ? DWORD(FOS_ALLOWMULTISELECT) : DWORD(0)));
	ApplyFilters(dlg.p, filters);
	if (title)
		dlg->SetTitle(title);
	if (FAILED(dlg->Show(HWND(owner))))
		return out;
	ComPtr<IShellItemArray> items;
	if (FAILED(dlg->GetResults(&items)))
		return out;
	DWORD count = 0;
	items->GetCount(&count);
	for (DWORD i = 0; i < count; ++i)
	{
		ComPtr<IShellItem> item;
		if (SUCCEEDED(items->GetItemAt(i, &item)))
		{
			auto p = ItemPath(item.p);
			if (!p.empty())
				out.push_back(p);
		}
	}
	return out;
}

std::filesystem::path SaveFileDialog(void* owner, const std::vector<FileFilter>& filters, const wchar_t* defExt, const std::wstring& defName, const wchar_t* title)
{
	ComPtr<IFileSaveDialog> dlg;
	if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
		return {};
	DWORD opts = 0;
	dlg->GetOptions(&opts);
	dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT);
	ApplyFilters(dlg.p, filters);
	if (defExt)
		dlg->SetDefaultExtension(defExt);
	if (!defName.empty())
		dlg->SetFileName(defName.c_str());
	if (title)
		dlg->SetTitle(title);
	if (FAILED(dlg->Show(HWND(owner))))
		return {};
	ComPtr<IShellItem> item;
	if (FAILED(dlg->GetResult(&item)))
		return {};
	return ItemPath(item.p);
}

std::filesystem::path PickFolderDialog(void* owner, const wchar_t* title)
{
	ComPtr<IFileOpenDialog> dlg;
	if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
		return {};
	DWORD opts = 0;
	dlg->GetOptions(&opts);
	dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
	if (title)
		dlg->SetTitle(title);
	if (FAILED(dlg->Show(HWND(owner))))
		return {};
	ComPtr<IShellItem> item;
	if (FAILED(dlg->GetResult(&item)))
		return {};
	return ItemPath(item.p);
}
