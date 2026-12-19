// SubImage Maker - Metin2 için DDS atlas ve .sub düzenleyici.
// Win32 + Direct3D 11 + Dear ImGui. Client kaynağından bağımsızdır.

#include "Lang.h"
#include "Atlas.h"
#include "Dialogs.h"

#include "imgui.h"
#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <d3d11.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace fs = std::filesystem;

// ---------------------------------------------------------------------------
// D3D11

static ID3D11Device* g_device = nullptr;
static ID3D11DeviceContext* g_context = nullptr;
static IDXGISwapChain* g_swapChain = nullptr;
static ID3D11RenderTargetView* g_rtv = nullptr;
static UINT g_resizeW = 0, g_resizeH = 0;
static HWND g_hwnd = nullptr;
static std::vector<fs::path> g_dropped;
static bool g_closeRequested = false;

static void CreateRenderTarget()
{
	ID3D11Texture2D* back = nullptr;
	g_swapChain->GetBuffer(0, IID_PPV_ARGS(&back));
	if (back)
	{
		g_device->CreateRenderTargetView(back, nullptr, &g_rtv);
		back->Release();
	}
}

static void CleanupRenderTarget()
{
	if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; }
}

static bool CreateDeviceD3D(HWND hwnd)
{
	DXGI_SWAP_CHAIN_DESC sd{};
	sd.BufferCount = 2;
	sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	sd.BufferDesc.RefreshRate.Numerator = 60;
	sd.BufferDesc.RefreshRate.Denominator = 1;
	sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.OutputWindow = hwnd;
	sd.SampleDesc.Count = 1;
	sd.Windowed = TRUE;
	sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

	const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
	D3D_FEATURE_LEVEL got;
	HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &sd, &g_swapChain, &g_device, &got, &g_context);
	if (hr == DXGI_ERROR_UNSUPPORTED)
		hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &sd, &g_swapChain, &g_device, &got, &g_context);
	if (FAILED(hr))
		return false;
	CreateRenderTarget();
	return true;
}

static void CleanupDeviceD3D()
{
	CleanupRenderTarget();
	if (g_swapChain) { g_swapChain->Release(); g_swapChain = nullptr; }
	if (g_context) { g_context->Release(); g_context = nullptr; }
	if (g_device) { g_device->Release(); g_device = nullptr; }
}

// Her resim için bir D3D dokusu; resim bellekte kalmadığında doku da silinir.
class TextureCache
{
public:
	~TextureCache() { Clear(); }

	ImTextureID Get(const ImagePtr& img)
	{
		if (!img || img->Empty())
			return ImTextureID(0);
		auto it = map_.find(img.get());
		if (it != map_.end() && !it->second.ref.expired())
			return ImTextureID(it->second.srv);
		if (it != map_.end())
		{
			it->second.srv->Release();
			map_.erase(it);
		}
		ID3D11ShaderResourceView* srv = Create(*img);
		if (!srv)
			return ImTextureID(0);
		map_[img.get()] = { img, srv };
		return ImTextureID(srv);
	}

	void Collect()
	{
		for (auto it = map_.begin(); it != map_.end();)
		{
			if (it->second.ref.expired())
			{
				it->second.srv->Release();
				it = map_.erase(it);
			}
			else
				++it;
		}
	}

	void Clear()
	{
		for (auto& kv : map_)
			kv.second.srv->Release();
		map_.clear();
	}

private:
	struct Entry
	{
		std::weak_ptr<const Image> ref;
		ID3D11ShaderResourceView* srv;
	};
	std::map<const Image*, Entry> map_;

	static ID3D11ShaderResourceView* Create(const Image& img)
	{
		D3D11_TEXTURE2D_DESC desc{};
		desc.Width = UINT(img.w);
		desc.Height = UINT(img.h);
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_IMMUTABLE;
		desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		D3D11_SUBRESOURCE_DATA sub{};
		sub.pSysMem = img.rgba.data();
		sub.SysMemPitch = UINT(img.w * 4);
		ID3D11Texture2D* tex = nullptr;
		if (FAILED(g_device->CreateTexture2D(&desc, &sub, &tex)))
			return nullptr;
		ID3D11ShaderResourceView* srv = nullptr;
		D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
		sd.Format = desc.Format;
		sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		sd.Texture2D.MipLevels = 1;
		g_device->CreateShaderResourceView(tex, &sd, &srv);
		tex->Release();
		return srv;
	}
};

static std::wstring Widen(const std::string& s)
{
	if (s.empty())
		return {};
	int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
	std::wstring w(size_t(n), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &w[0], n);
	return w;
}

// ---------------------------------------------------------------------------
// Uygulama

static std::vector<FileFilter> ImageFilters()
{
	return {
	{ TrW(L"Images (png, tga, bmp, jpg, dds)", L"Resimler (png, tga, bmp, jpg, dds)"), L"*.png;*.tga;*.bmp;*.jpg;*.jpeg;*.dds" },
	{ TrW(L"All files", L"Tüm dosyalar"), L"*.*" },
	};
}
static std::vector<FileFilter> ProjectFilters()
{
	return {
	{ TrW(L"SubImage Maker project (*.json)", L"SubImage Maker projesi (*.json)"), L"*.json" },
	};
}
static std::vector<FileFilter> DdsFilters()
{
	return { { L"DDS (*.dds)", L"*.dds" } };
}

// Dil ayarı: %APPDATA%\SubImageMaker\settings.ini
static fs::path SettingsPath()
{
	wchar_t buf[MAX_PATH];
	DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
	if (n == 0 || n >= MAX_PATH)
		return {};
	return fs::path(buf) / L"SubImageMaker" / L"settings.ini";
}

static void LoadSettings()
{
	auto p = SettingsPath();
	if (p.empty())
		return;
	std::ifstream f(p);
	std::string line;
	while (std::getline(f, line))
		if (line.rfind("language=", 0) == 0)
			SetLanguage(line.substr(9, 2) == "tr" ? Language::Turkish : Language::English);
}

static void SaveSettings()
{
	auto p = SettingsPath();
	if (p.empty())
		return;
	std::error_code ec;
	fs::create_directories(p.parent_path(), ec);
	std::ofstream f(p, std::ios::trunc);
	f << "language=" << (GetLanguage() == Language::Turkish ? "tr" : "en") << "\n";
}

enum class PendingAction
{
	None,
	New,
	Open,
	Import,
	Exit,
};

class App
{
public:
	bool wantExit = false;

	void Frame();
	void OnDropped(const std::vector<fs::path>& files);
	void OnCloseRequested() { Request(PendingAction::Exit); }
	std::wstring Title() const;

private:
	Atlas atlas_;
	fs::path projectPath_;
	bool dirty_ = false;
	int version_ = 0;

	std::vector<Atlas> undo_, redo_;

	int selected_ = 0;
	char nameBuf_[256] = {};
	int nameBufFor_ = -1;

	// görünüm
	float zoom_ = 1.f;
	ImVec2 pan_ = ImVec2(0, 0);
	bool fitRequested_ = true;
	int grid_ = 8;
	bool snap_ = true;
	bool showGrid_ = true;
	bool showLabels_ = true;
	bool autoSize_ = true;

	// DXT önizleme
	bool dxtPreview_ = false;
	ImagePtr previewImg_;
	int previewVersion_ = -1;

	// sürükleme
	int dragId_ = 0;
	ImVec2 dragStartMouse_;
	int dragStartX_ = 0, dragStartY_ = 0;
	bool dragUndoPushed_ = false;
	bool dragActive_ = false;

	// durum
	std::string status_;
	bool statusError_ = false;
	std::vector<std::string> warnings_;
	bool openWarnings_ = false;

	PendingAction pending_ = PendingAction::None;
	bool openUnsaved_ = false;
	bool openExportConfirm_ = false;
	std::string exportConfirmText_;

	TextureCache textures_;

	void Status(const std::string& s, bool error = false) { status_ = s; statusError_ = error; }
	void ShowWarnings(const std::vector<std::string>& w)
	{
		if (w.empty())
			return;
		warnings_ = w;
		openWarnings_ = true;
	}

	void PushUndo()
	{
		undo_.push_back(atlas_);
		if (undo_.size() > 80)
			undo_.erase(undo_.begin());
		redo_.clear();
		Changed();
	}
	void Changed() { dirty_ = true; ++version_; }
	void Undo();
	void Redo();

	void Request(PendingAction a);
	void Run(PendingAction a);
	void NewProject();
	void OpenProject();
	void ImportDds();
	bool Save(bool saveAs);
	void AddImages();
	void AddFiles(const std::vector<fs::path>& files);
	void ReplaceImage(Piece& p);
	void DeleteSelected();
	void AutoPack();
	void Export(bool confirmed);
	void BuildPreview();

	void DrawMenu();
	void DrawToolbar();
	void DrawPieceList(float w, float h);
	void DrawCanvas(float w, float h);
	void DrawInspector(float w, float h);
	void DrawStatusBar();
	void DrawModals();
	void HandleShortcuts();
};

std::wstring App::Title() const
{
	std::wstring t = L"SubImage Maker - ";
	t += projectPath_.empty() ? std::wstring(TrW(L"New project", L"Yeni proje")) : projectPath_.filename().wstring();
	if (dirty_)
		t += L" *";
	return t;
}

void App::Undo()
{
	if (undo_.empty())
		return;
	redo_.push_back(atlas_);
	atlas_ = undo_.back();
	undo_.pop_back();
	Changed();
	if (!atlas_.Find(selected_))
		selected_ = 0;
	nameBufFor_ = -1;
}

void App::Redo()
{
	if (redo_.empty())
		return;
	undo_.push_back(atlas_);
	atlas_ = redo_.back();
	redo_.pop_back();
	Changed();
	if (!atlas_.Find(selected_))
		selected_ = 0;
	nameBufFor_ = -1;
}

void App::Request(PendingAction a)
{
	if (dirty_ && (a == PendingAction::New || a == PendingAction::Open || a == PendingAction::Import || a == PendingAction::Exit))
	{
		pending_ = a;
		openUnsaved_ = true;
		return;
	}
	Run(a);
}

void App::Run(PendingAction a)
{
	switch (a)
	{
	case PendingAction::New: NewProject(); break;
	case PendingAction::Open: OpenProject(); break;
	case PendingAction::Import: ImportDds(); break;
	case PendingAction::Exit: wantExit = true; break;
	default: break;
	}
}

void App::NewProject()
{
	atlas_ = Atlas();
	projectPath_.clear();
	undo_.clear();
	redo_.clear();
	selected_ = 0;
	dirty_ = false;
	++version_;
	fitRequested_ = true;
	Status(Tr("New project.", "Yeni proje."));
}

void App::OpenProject()
{
	auto files = OpenFilesDialog(g_hwnd, ProjectFilters(), false, TrW(L"Open project", L"Proje aç"));
	if (files.empty())
		return;
	Atlas a;
	std::vector<std::string> warn;
	std::string err;
	if (!LoadProject(files[0], a, warn, err))
	{
		Status(err, true);
		return;
	}
	atlas_ = std::move(a);
	projectPath_ = files[0];
	undo_.clear();
	redo_.clear();
	selected_ = 0;
	dirty_ = false;
	++version_;
	fitRequested_ = true;
	Status(Tr("Project opened: ", "Proje açıldı: ") + ToUtf8(projectPath_.filename()));
	ShowWarnings(warn);
}

void App::ImportDds()
{
	auto files = OpenFilesDialog(g_hwnd, DdsFilters(), false, TrW(L"Import DDS and .sub files", L"DDS ve .sub dosyalarını içe aktar"));
	if (files.empty())
		return;
	Atlas a;
	std::vector<std::string> warn;
	std::string err;
	if (!ImportDdsWithSubs(files[0], a, warn, err))
	{
		Status(err, true);
		return;
	}
	atlas_ = std::move(a);
	projectPath_.clear();
	undo_.clear();
	redo_.clear();
	selected_ = 0;
	dirty_ = true;
	++version_;
	fitRequested_ = true;
	Status(std::to_string(atlas_.pieces.size()) + Tr(" pieces imported: ", " parça içe aktarıldı: ") + ToUtf8(files[0].filename()));
	ShowWarnings(warn);
}

bool App::Save(bool saveAs)
{
	fs::path path = projectPath_;
	if (saveAs || path.empty())
	{
		path = SaveFileDialog(g_hwnd, ProjectFilters(), L"json", Widen(atlas_.imageName), TrW(L"Save project", L"Projeyi kaydet"));
		if (path.empty())
			return false;
	}
	std::string err;
	if (!SaveProject(path, atlas_, err))
	{
		Status(err, true);
		return false;
	}
	projectPath_ = path;
	dirty_ = false;
	Status(Tr("Saved: ", "Kaydedildi: ") + ToUtf8(path.filename()));
	return true;
}

void App::AddImages()
{
	AddFiles(OpenFilesDialog(g_hwnd, ImageFilters(), true, TrW(L"Add images", L"Resim ekle")));
}

void App::AddFiles(const std::vector<fs::path>& files)
{
	if (files.empty())
		return;

	// Tek bir .json bırakıldıysa proje olarak aç.
	if (files.size() == 1 && ToLower(ToUtf8(files[0].extension())) == ".json")
	{
		if (dirty_)
		{
			Status(Tr("Save or close the current project first.", "Önce mevcut projeyi kaydet ya da kapat."), true);
			return;
		}
		Atlas a;
		std::vector<std::string> warn;
		std::string err;
		if (!LoadProject(files[0], a, warn, err))
		{
			Status(err, true);
			return;
		}
		atlas_ = std::move(a);
		projectPath_ = files[0];
		undo_.clear();
		redo_.clear();
		selected_ = 0;
		dirty_ = false;
		++version_;
		fitRequested_ = true;
		Status(Tr("Project opened.", "Proje açıldı."));
		ShowWarnings(warn);
		return;
	}

	PushUndo();
	std::vector<std::string> warn;
	int added = 0, unplaced = 0;
	for (auto& f : files)
	{
		std::string ext = ToLower(ToUtf8(f.extension()));
		if (ext == ".sub" || ext == ".json")
		{
			warn.push_back(ToUtf8(f.filename()) + Tr(": not an image, skipped. (for .sub use File > Import DDS)", ": resim değil, atlandı. (.sub için Dosya > DDS içe aktar)"));
			continue;
		}
		auto img = std::make_shared<Image>();
		std::string err;
		if (!LoadImageFile(f, *img, err))
		{
			warn.push_back(err);
			continue;
		}
		int id = atlas_.AddPiece(ToUtf8(f.stem()), f, img);
		Piece* p = atlas_.Find(id);
		for (auto& o : atlas_.pieces)
			if (o.id != id && atlas_.Overlaps(*p, o))
			{
				++unplaced;
				break;
			}
		if (atlas_.OutOfBounds(*p))
			++unplaced;
		selected_ = id;
		++added;
	}
	if (added == 0)
	{
		undo_.pop_back();
		--version_;
	}
	if (unplaced)
		Status(std::to_string(added) + Tr(" pieces added, ", " parça eklendi, ") + std::to_string(unplaced) + Tr(" could not be placed. Try \"Auto pack\".", " tanesine boş yer bulunamadı. \"Otomatik yerleştir\"i dene."), true);
	else if (added)
		Status(std::to_string(added) + Tr(" pieces added.", " parça eklendi."));
	ShowWarnings(warn);
}

void App::ReplaceImage(Piece& p)
{
	auto files = OpenFilesDialog(g_hwnd, ImageFilters(), false, TrW(L"Replace image", L"Resmi değiştir"));
	if (files.empty())
		return;
	auto img = std::make_shared<Image>();
	std::string err;
	if (!LoadImageFile(files[0], *img, err))
	{
		Status(err, true);
		return;
	}
	int id = p.id;
	PushUndo();
	Piece* q = atlas_.Find(id);
	q->image = img;
	q->source = files[0];
	Status(Tr("Image replaced: ", "Resim değiştirildi: ") + q->name);
}

void App::DeleteSelected()
{
	int idx = atlas_.IndexOf(selected_);
	if (idx < 0)
		return;
	PushUndo();
	std::string name = atlas_.pieces[size_t(idx)].name;
	atlas_.pieces.erase(atlas_.pieces.begin() + idx);
	selected_ = atlas_.pieces.empty() ? 0 : atlas_.pieces[size_t(std::min<int>(idx, int(atlas_.pieces.size()) - 1))].id;
	Status(Tr("Deleted: ", "Silindi: ") + name);
}

void App::AutoPack()
{
	if (atlas_.pieces.empty())
		return;
	Atlas backup = atlas_;
	std::string err;
	if (!atlas_.AutoPack(autoSize_, err))
	{
		atlas_ = backup;
		Status(err, true);
		return;
	}
	undo_.push_back(backup);
	redo_.clear();
	Changed();
	fitRequested_ = true;
	char buf[128];
	snprintf(buf, sizeof(buf), Tr("Packed: %dx%d, fill %.0f%%", "Yerleştirildi: %dx%d, doluluk %%%.0f"), atlas_.width, atlas_.height, atlas_.FillRatio() * 100.f);
	Status(buf);
}

void App::Export(bool confirmed)
{
	if (atlas_.pieces.empty())
	{
		Status(Tr("Add some pieces before exporting.", "Export için önce parça ekle."), true);
		return;
	}
	if (!confirmed)
	{
		std::string text;
		auto problems = atlas_.ProblemIds();
		if (!problems.empty())
			text += std::to_string(problems.size()) + Tr(" pieces overlap or are outside the atlas.\n", " parça çakışıyor ya da atlasın dışına taşıyor.\n");
		if (atlas_.format == DxtFormat::DXT1)
			for (auto& p : atlas_.pieces)
				if (p.image->HasAlpha())
				{
					text += Tr("DXT1 has no alpha, but some pieces are transparent (", "DXT1 alfa saklamaz, saydam parçalar var (") + p.name + Tr("...). DXT5 is recommended.\n", "...). DXT5 önerilir.\n");
					break;
				}
		if (!text.empty())
		{
			exportConfirmText_ = text;
			openExportConfirm_ = true;
			return;
		}
	}
	fs::path dir = atlas_.exportDir;
	if (dir.empty())
	{
		dir = PickFolderDialog(g_hwnd, TrW(L"Select export folder", L"Export klasörü seç"));
		if (dir.empty())
			return;
		atlas_.exportDir = dir;
		Changed();
	}
	int subs = 0;
	std::string err;
	if (!ExportAtlas(atlas_, dir, subs, err))
	{
		Status(err, true);
		return;
	}
	Status(Tr("Exported: ", "Export edildi: ") + atlas_.imageName + ".dds + " + std::to_string(subs) + " .sub -> " + ToUtf8(dir));
}

void App::BuildPreview()
{
	auto t0 = std::chrono::steady_clock::now();
	Image composed = atlas_.Compose();
	previewImg_ = std::make_shared<Image>(DxtRoundTrip(composed, atlas_.format));
	previewVersion_ = version_;
	auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
	Status(std::string(DxtFormatName(atlas_.format)) + Tr(" preview ready (", " önizleme hazır (") + std::to_string(ms) + " ms).");
}

void App::OnDropped(const std::vector<fs::path>& files)
{
	AddFiles(files);
}

// ---------------------------------------------------------------------------
// Arayüz

void App::HandleShortcuts()
{
	ImGuiIO& io = ImGui::GetIO();
	if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false))
		Save(io.KeyShift);
	if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_O, false))
		Request(PendingAction::Open);
	if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_N, false))
		Request(PendingAction::New);
	if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_E, false))
		Export(false);

	if (io.WantTextInput)
		return;

	if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z))
		Undo();
	if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y))
		Redo();
	if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
		DeleteSelected();
	if (!io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false))
		fitRequested_ = true;

	if (Piece* p = atlas_.Find(selected_))
	{
		int step = io.KeyShift ? 10 : 1;
		int dx = 0, dy = 0;
		if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) dx -= step;
		if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) dx += step;
		if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) dy -= step;
		if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) dy += step;
		if ((dx || dy) && !p->locked)
		{
			int id = p->id;
			PushUndo();
			p = atlas_.Find(id);
			p->x += dx;
			p->y += dy;
		}
	}
}

void App::DrawMenu()
{
	if (!ImGui::BeginMenuBar())
		return;
	if (ImGui::BeginMenu(Tr("File", "Dosya")))
	{
		if (ImGui::MenuItem(Tr("New project", "Yeni proje"), "Ctrl+N")) Request(PendingAction::New);
		if (ImGui::MenuItem(Tr("Open project...", "Proje aç..."), "Ctrl+O")) Request(PendingAction::Open);
		if (ImGui::MenuItem(Tr("Save", "Kaydet"), "Ctrl+S")) Save(false);
		if (ImGui::MenuItem(Tr("Save as...", "Farklı kaydet..."), "Ctrl+Shift+S")) Save(true);
		ImGui::Separator();
		if (ImGui::MenuItem(Tr("Add images...", "Resim ekle..."))) AddImages();
		if (ImGui::MenuItem(Tr("Import DDS + .sub...", "DDS + .sub içe aktar..."))) Request(PendingAction::Import);
		ImGui::Separator();
		if (ImGui::MenuItem(Tr("Export (DDS + .sub)", "Export (DDS + .sub)"), "Ctrl+E")) Export(false);
		if (ImGui::MenuItem(Tr("Change export folder...", "Export klasörünü değiştir...")))
		{
			auto d = PickFolderDialog(g_hwnd, TrW(L"Select export folder", L"Export klasörü seç"));
			if (!d.empty())
			{
				PushUndo();
				atlas_.exportDir = d;
			}
		}
		ImGui::Separator();
		if (ImGui::MenuItem(Tr("Exit", "Çıkış"))) Request(PendingAction::Exit);
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu(Tr("Edit", "Düzen")))
	{
		if (ImGui::MenuItem(Tr("Undo", "Geri al"), "Ctrl+Z", false, !undo_.empty())) Undo();
		if (ImGui::MenuItem(Tr("Redo", "Yinele"), "Ctrl+Y", false, !redo_.empty())) Redo();
		ImGui::Separator();
		if (ImGui::MenuItem(Tr("Delete selected piece", "Seçili parçayı sil"), "Del", false, selected_ != 0)) DeleteSelected();
		if (ImGui::MenuItem(Tr("Auto pack", "Otomatik yerleştir"))) AutoPack();
		if (ImGui::MenuItem(Tr("Lock all", "Tümünü kilitle")))
		{
			PushUndo();
			for (auto& p : atlas_.pieces) p.locked = true;
		}
		if (ImGui::MenuItem(Tr("Unlock all", "Tüm kilitleri aç")))
		{
			PushUndo();
			for (auto& p : atlas_.pieces) p.locked = false;
		}
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu(Tr("View", "Görünüm")))
	{
		if (ImGui::MenuItem(Tr("Fit to screen", "Ekrana sığdır"), "F")) fitRequested_ = true;
		if (ImGui::MenuItem("%100")) { zoom_ = 1.f; fitRequested_ = false; }
		ImGui::MenuItem(Tr("Grid", "Izgara"), nullptr, &showGrid_);
		ImGui::MenuItem(Tr("Piece names", "Parça adları"), nullptr, &showLabels_);
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu(Tr("Language", "Dil")))
	{
		if (ImGui::MenuItem("English", nullptr, GetLanguage() == Language::English))
		{
			SetLanguage(Language::English);
			SaveSettings();
		}
		if (ImGui::MenuItem("Türkçe", nullptr, GetLanguage() == Language::Turkish))
		{
			SetLanguage(Language::Turkish);
			SaveSettings();
		}
		ImGui::EndMenu();
	}
	ImGui::EndMenuBar();
}

static bool SizeCombo(const char* label, int& v)
{
	static const int sizes[] = { 16, 32, 64, 128, 256, 512, 1024, 2048, 4096 };
	bool changed = false;
	char cur[16];
	snprintf(cur, sizeof(cur), "%d", v);
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4.5f);
	if (ImGui::BeginCombo(label, cur))
	{
		for (int s : sizes)
		{
			char b[16];
			snprintf(b, sizeof(b), "%d", s);
			if (ImGui::Selectable(b, s == v))
			{
				v = s;
				changed = true;
			}
		}
		ImGui::EndCombo();
	}
	return changed;
}

void App::DrawToolbar()
{
	if (ImGui::Button(Tr("Add images", "Resim ekle"))) AddImages();
	ImGui::SameLine();
	if (ImGui::Button(Tr("Auto pack", "Otomatik yerleştir"))) AutoPack();
	ImGui::SameLine();
	ImGui::Checkbox(Tr("Auto size", "Boyutu otomatik seç"), &autoSize_);
	ImGui::SameLine();
	ImGui::TextDisabled("|");
	ImGui::SameLine();

	int w = atlas_.width, h = atlas_.height;
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted("Atlas");
	ImGui::SameLine();
	if (SizeCombo("##w", w)) { PushUndo(); atlas_.width = w; }
	ImGui::SameLine();
	ImGui::TextUnformatted("x");
	ImGui::SameLine();
	if (SizeCombo("##h", h)) { PushUndo(); atlas_.height = h; }
	ImGui::SameLine();

	int fmt = int(atlas_.format);
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4.5f);
	if (ImGui::Combo("##fmt", &fmt, "DXT1\0DXT3\0DXT5\0"))
	{
		PushUndo();
		atlas_.format = DxtFormat(fmt);
	}
	ImGui::SameLine();
	ImGui::TextDisabled("|");
	ImGui::SameLine();
	if (ImGui::Checkbox(Tr("DXT preview", "DXT önizleme"), &dxtPreview_) && !dxtPreview_)
		previewImg_.reset();
	ImGui::SameLine();
	ImGui::TextDisabled("|");
	ImGui::SameLine();
	if (ImGui::Button("Export")) Export(false);
}

void App::DrawPieceList(float w, float h)
{
	ImGui::BeginChild("pieces", ImVec2(w, h), ImGuiChildFlags_Borders);
	ImGui::TextUnformatted(Tr("Pieces", "Parçalar"));
	ImGui::Separator();

	auto problems = atlas_.ProblemIds();
	float btnH = ImGui::GetFrameHeightWithSpacing() * 2.f + ImGui::GetStyle().ItemSpacing.y;
	ImGui::BeginChild("list", ImVec2(0, -btnH));
	int moveFrom = -1, moveTo = -1;
	for (size_t i = 0; i < atlas_.pieces.size(); ++i)
	{
		auto& p = atlas_.pieces[i];
		bool bad = std::find(problems.begin(), problems.end(), p.id) != problems.end();
		ImGui::PushID(p.id);
		if (bad)
			ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 110, 110, 255));
		char label[300];
		snprintf(label, sizeof(label), "%s%s", p.locked ? "[K] " : "", p.name.c_str());
		if (ImGui::Selectable(label, selected_ == p.id))
			selected_ = p.id;
		if (bad)
			ImGui::PopStyleColor();
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s\n%dx%d  (%d, %d)%s", p.name.c_str(), p.W(), p.H(), p.x, p.y, bad ? Tr("\nOverlapping or out of bounds", "\nÇakışıyor ya da taşıyor") : "");
		// sürükleyerek sırala (çizim sırası)
		if (ImGui::IsItemActive() && !ImGui::IsItemHovered())
		{
			int next = int(i) + (ImGui::GetMouseDragDelta(0).y < 0.f ? -1 : 1);
			if (next >= 0 && next < int(atlas_.pieces.size()))
			{
				moveFrom = int(i);
				moveTo = next;
				ImGui::ResetMouseDragDelta();
			}
		}
		// Boyutu sağa yasla; ad uzunsa üst üste binmesin diye gösterme.
		char sizeText[32];
		snprintf(sizeText, sizeof(sizeText), "%dx%d", p.W(), p.H());
		float sizeW = ImGui::CalcTextSize(sizeText).x;
		float rowW = ImGui::GetContentRegionMax().x;
		if (ImGui::CalcTextSize(label).x + sizeW + ImGui::GetFontSize() < rowW)
		{
			ImGui::SameLine(rowW - sizeW);
			ImGui::TextDisabled("%s", sizeText);
		}
		ImGui::PopID();
	}
	if (atlas_.pieces.empty())
		ImGui::TextWrapped(Tr("Drag and drop images here or pick them with \"+ Add\".", "Resimleri buraya sürükle bırak ya da \"+ Ekle\" ile seç."));
	ImGui::EndChild();
	if (moveFrom >= 0)
	{
		PushUndo();
		std::swap(atlas_.pieces[size_t(moveFrom)], atlas_.pieces[size_t(moveTo)]);
	}

	float bw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
	if (ImGui::Button(Tr("+ Add", "+ Ekle"), ImVec2(bw, 0))) AddImages();
	ImGui::SameLine();
	ImGui::BeginDisabled(selected_ == 0);
	if (ImGui::Button(Tr("- Delete", "- Sil"), ImVec2(bw, 0))) DeleteSelected();
	ImGui::EndDisabled();
	if (ImGui::Button(Tr("Import DDS + .sub", "DDS + .sub içe aktar"), ImVec2(-1, 0))) Request(PendingAction::Import);
	ImGui::EndChild();
}

void App::DrawCanvas(float w, float h)
{
	ImGui::BeginChild("canvas", ImVec2(w, h), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMove);
	ImGuiIO& io = ImGui::GetIO();
	ImVec2 c0 = ImGui::GetCursorScreenPos();
	ImVec2 csz = ImGui::GetContentRegionAvail();
	if (csz.x < 50) csz.x = 50;
	if (csz.y < 50) csz.y = 50;
	ImVec2 c1(c0.x + csz.x, c0.y + csz.y);

	ImGui::InvisibleButton("canvas_btn", csz, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
	bool hovered = ImGui::IsItemHovered();

	if (fitRequested_)
	{
		float zx = (csz.x - 40.f) / float(atlas_.width);
		float zy = (csz.y - 40.f) / float(atlas_.height);
		zoom_ = std::max(0.02f, std::min(zx, zy));
		pan_ = ImVec2((csz.x - atlas_.width * zoom_) * 0.5f, (csz.y - atlas_.height * zoom_) * 0.5f);
		fitRequested_ = false;
	}

	auto toScreen = [&](float x, float y) { return ImVec2(c0.x + pan_.x + x * zoom_, c0.y + pan_.y + y * zoom_); };
	auto toAtlas = [&](ImVec2 s) { return ImVec2((s.x - c0.x - pan_.x) / zoom_, (s.y - c0.y - pan_.y) / zoom_); };

	// yakınlaştırma (fare altındaki nokta sabit)
	if (hovered && io.MouseWheel != 0.f)
	{
		ImVec2 m = toAtlas(io.MousePos);
		float nz = std::clamp(zoom_ * std::pow(1.2f, io.MouseWheel), 0.02f, 32.f);
		pan_ = ImVec2(io.MousePos.x - c0.x - m.x * nz, io.MousePos.y - c0.y - m.y * nz);
		zoom_ = nz;
	}
	// kaydırma: orta/sağ tuş ya da Space + sol tuş
	bool spacePan = ImGui::IsKeyDown(ImGuiKey_Space) && !io.WantTextInput;
	if (ImGui::IsItemActive() && (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.f) || ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.f) || (spacePan && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.f))))
	{
		pan_.x += io.MouseDelta.x;
		pan_.y += io.MouseDelta.y;
	}

	ImDrawList* dl = ImGui::GetWindowDrawList();
	dl->PushClipRect(c0, c1, true);
	dl->AddRectFilled(c0, c1, IM_COL32(32, 32, 36, 255));

	ImVec2 a0 = toScreen(0, 0), a1 = toScreen(float(atlas_.width), float(atlas_.height));
	// dama deseni (boş alan)
	{
		float tile = 16.f;
		while (tile * zoom_ < 8.f)
			tile *= 2.f;
		ImVec2 v0 = toAtlas(c0), v1 = toAtlas(c1);
		int tx0 = std::max(0, int(v0.x / tile)), ty0 = std::max(0, int(v0.y / tile));
		int tx1 = std::min(int(std::ceil(atlas_.width / tile)), int(v1.x / tile) + 1);
		int ty1 = std::min(int(std::ceil(atlas_.height / tile)), int(v1.y / tile) + 1);
		dl->AddRectFilled(a0, a1, IM_COL32(70, 70, 76, 255));
		for (int ty = ty0; ty < ty1; ++ty)
			for (int tx = tx0; tx < tx1; ++tx)
				if ((tx + ty) & 1)
				{
					float x0 = tx * tile, y0 = ty * tile;
					float x1 = std::min(x0 + tile, float(atlas_.width)), y1 = std::min(y0 + tile, float(atlas_.height));
					dl->AddRectFilled(toScreen(x0, y0), toScreen(x1, y1), IM_COL32(90, 90, 96, 255));
				}
	}

	// Önizleme eskidiyse sürükleme bitince yeniden oluştur.
	if (dxtPreview_ && previewVersion_ != version_ && !dragId_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
		BuildPreview();
	bool previewOk = dxtPreview_ && previewImg_ && previewVersion_ == version_;
	if (previewOk)
		dl->AddImage(textures_.Get(previewImg_), a0, a1);
	else
		for (auto& p : atlas_.pieces)
			dl->AddImage(textures_.Get(p.image), toScreen(float(p.x), float(p.y)), toScreen(float(p.x + p.W()), float(p.y + p.H())));

	// ızgara
	if (showGrid_ && grid_ > 1 && grid_ * zoom_ >= 6.f)
	{
		ImVec2 v0 = toAtlas(c0), v1 = toAtlas(c1);
		int gx0 = std::max(0, int(v0.x / grid_)) * grid_, gx1 = std::min(atlas_.width, int(v1.x) + grid_);
		int gy0 = std::max(0, int(v0.y / grid_)) * grid_, gy1 = std::min(atlas_.height, int(v1.y) + grid_);
		for (int x = gx0; x <= gx1; x += grid_)
			dl->AddLine(toScreen(float(x), float(std::max(0, gy0))), toScreen(float(x), float(gy1)), IM_COL32(255, 255, 255, 18));
		for (int y = gy0; y <= gy1; y += grid_)
			dl->AddLine(toScreen(float(std::max(0, gx0)), float(y)), toScreen(float(gx1), float(y)), IM_COL32(255, 255, 255, 18));
	}

	// parça çerçeveleri
	auto problems = atlas_.ProblemIds();
	for (auto& p : atlas_.pieces)
	{
		bool bad = std::find(problems.begin(), problems.end(), p.id) != problems.end();
		ImVec2 p0 = toScreen(float(p.x), float(p.y)), p1 = toScreen(float(p.x + p.W()), float(p.y + p.H()));
		if (bad)
			dl->AddRectFilled(p0, p1, IM_COL32(255, 40, 40, 60));
		ImU32 col = p.id == selected_ ? IM_COL32(255, 215, 0, 255) : bad ? IM_COL32(255, 70, 70, 255) : IM_COL32(255, 255, 255, 90);
		dl->AddRect(p0, p1, col, 0.f, 0, p.id == selected_ ? 2.f : 1.f);
		if (showLabels_ && (p1.x - p0.x) > 30.f && (p1.y - p0.y) > ImGui::GetFontSize())
		{
			std::string label = (p.locked ? "[K] " : "") + p.name;
			dl->PushClipRect(p0, p1, true);
			dl->AddRectFilled(p0, ImVec2(p0.x + ImGui::CalcTextSize(label.c_str()).x + 6, p0.y + ImGui::GetFontSize() + 2), IM_COL32(0, 0, 0, 150));
			dl->AddText(ImVec2(p0.x + 3, p0.y + 1), IM_COL32(255, 255, 255, 230), label.c_str());
			dl->PopClipRect();
		}
	}
	dl->AddRect(ImVec2(a0.x - 1, a0.y - 1), ImVec2(a1.x + 1, a1.y + 1), IM_COL32(200, 200, 200, 255));
	dl->PopClipRect();

	// seçme ve sürükleme
	ImVec2 m = toAtlas(io.MousePos);
	auto pieceAt = [&](ImVec2 pt) -> Piece* {
		for (auto it = atlas_.pieces.rbegin(); it != atlas_.pieces.rend(); ++it)
			if (pt.x >= it->x && pt.y >= it->y && pt.x < it->x + it->W() && pt.y < it->y + it->H())
				return &*it;
		return nullptr;
	};

	if (hovered && !spacePan && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		Piece* p = pieceAt(m);
		selected_ = p ? p->id : 0;
		if (p && !p->locked)
		{
			dragId_ = p->id;
			dragStartMouse_ = m;
			dragStartX_ = p->x;
			dragStartY_ = p->y;
			dragUndoPushed_ = false;
			dragActive_ = false;
		}
		else if (p && p->locked)
			Status(p->name + Tr(" is locked. Unlock it in the right panel to move it.", " kilitli. Taşımak için sağ panelden kilidi aç."));
	}
	if (dragId_ && ImGui::IsMouseDown(ImGuiMouseButton_Left))
	{
		// Sadece tıklamak parçayı oynatmasın: fare eşiği geçene kadar hareket yok.
		if (ImGui::IsMouseDragging(ImGuiMouseButton_Left))
			dragActive_ = true;
		Piece* p = dragActive_ ? atlas_.Find(dragId_) : nullptr;
		if (p)
		{
			// Izgara adımı göreli: parçanın ızgaraya göre kayıklığı korunur.
			float ddx = m.x - dragStartMouse_.x, ddy = m.y - dragStartMouse_.y;
			bool snap = snap_ != io.KeyAlt; // Alt ile geçici olarak kapat
			int step = (snap && grid_ > 1) ? grid_ : 1;
			int nx = dragStartX_ + int(std::lround(ddx / step)) * step;
			int ny = dragStartY_ + int(std::lround(ddy / step)) * step;
			if (nx != p->x || ny != p->y)
			{
				if (!dragUndoPushed_)
				{
					PushUndo();
					dragUndoPushed_ = true;
					p = atlas_.Find(dragId_);
				}
				else
					Changed();
				p->x = nx;
				p->y = ny;
			}
		}
	}
	else
		dragId_ = 0;

	if (hovered && !dragId_)
	{
		if (Piece* p = pieceAt(m))
			ImGui::SetTooltip("%s\nx %d  y %d  w %d  h %d", p->name.c_str(), p->x, p->y, p->W(), p->H());
	}

	// sol altta imleç koordinatı ve zoom
	char info[96];
	snprintf(info, sizeof(info), "%d, %d   %%%.0f", int(std::floor(m.x)), int(std::floor(m.y)), zoom_ * 100.f);
	ImGui::GetWindowDrawList()->AddText(ImVec2(c0.x + 6, c1.y - ImGui::GetFontSize() - 4), IM_COL32(200, 200, 200, 200), info);

	ImGui::EndChild();
}

void App::DrawInspector(float w, float h)
{
	ImGui::BeginChild("inspector", ImVec2(w, h), ImGuiChildFlags_Borders);

	ImGui::SeparatorText(Tr("Selected piece", "Seçili parça"));
	if (Piece* p = atlas_.Find(selected_))
	{
		int id = p->id;
		if (nameBufFor_ != id)
		{
			snprintf(nameBuf_, sizeof(nameBuf_), "%s", p->name.c_str());
			nameBufFor_ = id;
		}
		ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 3.f);
		ImGui::InputText(Tr("Name", "Ad"), nameBuf_, sizeof(nameBuf_));
		if (ImGui::IsItemDeactivatedAfterEdit())
		{
			std::string n = nameBuf_;
			if (!IsValidPieceName(n))
				Status(Tr("Invalid name: it contains characters not allowed in file names.", "Geçersiz ad: dosya adında kullanılamayan karakter var."), true);
			else if (n != p->name)
			{
				PushUndo();
				p = atlas_.Find(id);
				p->name = atlas_.UniqueName(n, id);
				if (p->name != n)
					Status(Tr("This name is taken, renamed to ", "Bu ad kullanılıyor, ") + p->name + Tr(".", " yapıldı."));
			}
			nameBufFor_ = -1;
		}
		p = atlas_.Find(id);
		ImGui::TextDisabled(".sub: %s.sub", p->name.c_str());

		int x = p->x, y = p->y;
		ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 3.f);
		if (ImGui::InputInt("X", &x))
		{
			PushUndo();
			atlas_.Find(id)->x = x;
		}
		ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 3.f);
		if (ImGui::InputInt("Y", &y))
		{
			PushUndo();
			atlas_.Find(id)->y = y;
		}
		p = atlas_.Find(id);
		ImGui::Text(Tr("Size: %d x %d", "Boyut: %d x %d"), p->W(), p->H());
		ImGui::Text("left %d  top %d", p->x, p->y);
		ImGui::Text("right %d  bottom %d", p->x + p->W(), p->y + p->H());
		bool locked = p->locked;
		if (ImGui::Checkbox(Tr("Locked (stays in place when auto packing)", "Kilitli (otomatik yerleştirmede yerinde kalır)"), &locked))
		{
			PushUndo();
			atlas_.Find(id)->locked = locked;
		}
		p = atlas_.Find(id);
		ImGui::TextWrapped(Tr("Source: %s", "Kaynak: %s"), p->source.empty() ? Tr("(imported from DDS)", "(DDS'ten içe aktarıldı)") : ToUtf8(p->source).c_str());

		if (ImGui::Button(Tr("Replace image...", "Resmi değiştir..."), ImVec2(-1, 0)))
			ReplaceImage(*p);
		p = atlas_.Find(id);
		if (p && ImGui::Button(Tr("Move to free spot", "Boş yere taşı"), ImVec2(-1, 0)))
		{
			int fx, fy;
			if (atlas_.FindFreeSpot(p->W(), p->H(), id, fx, fy))
			{
				PushUndo();
				p = atlas_.Find(id);
				p->x = fx;
				p->y = fy;
			}
			else
				Status(Tr("No free spot for this piece.", "Bu parça için boş yer yok."), true);
		}
		if (ImGui::Button(Tr("Delete", "Sil"), ImVec2(-1, 0)))
			DeleteSelected();

		if (Piece* q = atlas_.Find(selected_))
		{
			float maxW = ImGui::GetContentRegionAvail().x;
			float s = std::min(1.f, std::min(maxW / float(q->W()), 160.f / float(q->H())));
			ImGui::Image(textures_.Get(q->image), ImVec2(q->W() * s, q->H() * s));
		}
	}
	else
		ImGui::TextDisabled(Tr("Select a piece on the canvas or in the list.", "Tuvalden ya da listeden bir parça seç."));

	ImGui::SeparatorText("Atlas");
	{
		char buf[256];
		snprintf(buf, sizeof(buf), "%s", atlas_.imageName.c_str());
		ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 6.f);
		if (ImGui::InputText(Tr("DDS name", "DDS adı"), buf, sizeof(buf), ImGuiInputTextFlags_EnterReturnsTrue) || (ImGui::IsItemDeactivatedAfterEdit()))
		{
			if (IsValidPieceName(buf) && atlas_.imageName != buf)
			{
				PushUndo();
				atlas_.imageName = buf;
			}
		}
		int ver = atlas_.subVersion == 1 ? 1 : 0;
		ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 6.f);
		const char* verItems[] = { Tr("2.0 (relative to .sub folder)", "2.0 (.sub klasörüne göre)"), Tr("1.0 (relative to D:/Ymir Work/UI/)", "1.0 (D:/Ymir Work/UI/'ye göre)") };
		if (ImGui::Combo(Tr(".sub version", ".sub sürümü"), &ver, verItems, 2))
		{
			PushUndo();
			atlas_.subVersion = ver == 1 ? 1 : 2;
		}
		snprintf(buf, sizeof(buf), "%s", atlas_.imagePrefix.c_str());
		ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 6.f);
		if (ImGui::InputTextWithHint(Tr("Path prefix", "Yol öneki"), atlas_.subVersion == 1 ? Tr("e.g. dragonsoul/", "ör. dragonsoul/") : Tr("usually empty", "genelde boş"), buf, sizeof(buf), ImGuiInputTextFlags_EnterReturnsTrue) || ImGui::IsItemDeactivatedAfterEdit())
		{
			if (atlas_.imagePrefix != buf)
			{
				PushUndo();
				atlas_.imagePrefix = buf;
			}
		}
		ImGui::TextDisabled("image \"%s\"", atlas_.SubImagePath().c_str());
		ImGui::TextDisabled("-> %s", atlas_.ResolvedImagePath().c_str());
		if (atlas_.subVersion == 2 && (atlas_.imagePrefix.find(':') != std::string::npos))
			ImGui::TextColored(ImVec4(1, .7f, .3f, 1), "%s", Tr("2.0 appends this to the .sub folder; do not use a full path.", "2.0 bunu .sub klasörünün sonuna ekler; tam yol yazma."));

		int pad = atlas_.padding;
		ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 6.f);
		if (ImGui::InputInt(Tr("Padding (px)", "Boşluk (px)"), &pad))
		{
			PushUndo();
			atlas_.padding = std::clamp(pad, 0, 64);
		}
		bool png = atlas_.writePng;
		if (ImGui::Checkbox(Tr("Also write a PNG copy", "PNG kopyası da yaz"), &png))
		{
			PushUndo();
			atlas_.writePng = png;
		}
		ImGui::TextWrapped(Tr("Export folder: %s", "Export klasörü: %s"), atlas_.exportDir.empty() ? "(ilk export'ta sorulur)" : ToUtf8(atlas_.exportDir).c_str());
	}

	ImGui::SeparatorText(Tr("Canvas", "Tuval"));
	ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 6.f);
	ImGui::InputInt(Tr("Grid (px)", "Izgara (px)"), &grid_);
	grid_ = std::clamp(grid_, 1, 256);
	ImGui::Checkbox(Tr("Snap to grid (hold Alt to disable)", "Izgaraya yapıştır (Alt ile geçici kapat)"), &snap_);
	ImGui::Checkbox(Tr("Show grid", "Izgarayı göster"), &showGrid_);
	ImGui::Checkbox(Tr("Show piece names", "Parça adlarını göster"), &showLabels_);

	ImGui::SeparatorText(Tr("Shortcuts", "Kısayollar"));
	ImGui::TextDisabled(Tr("Wheel: zoom\nRight/middle button or Space: pan\nArrows: 1 px, Shift+Arrows: 10 px\nDel: delete, F: fit\nCtrl+Z / Ctrl+Y: undo / redo", "Tekerlek: yakınlaştır\nSağ/orta tuş ya da Space: kaydır\nOklar: 1 px, Shift+Oklar: 10 px\nDel: sil, F: sığdır\nCtrl+Z / Ctrl+Y: geri al / yinele"));

	ImGui::EndChild();
}

void App::DrawStatusBar()
{
	auto problems = atlas_.ProblemIds();
	auto dups = atlas_.DuplicateNames();
	ImGui::Text(Tr("%d pieces   %dx%d %s   fill %.0f%%", "%d parça   %dx%d %s   doluluk %%%.0f"), int(atlas_.pieces.size()), atlas_.width, atlas_.height, DxtFormatName(atlas_.format), atlas_.FillRatio() * 100.f);
	ImGui::SameLine();
	if (!problems.empty())
		ImGui::TextColored(ImVec4(1, .45f, .45f, 1), Tr("   %d pieces overlap or are out of bounds", "   %d parça çakışıyor/taşıyor"), int(problems.size()));
	else if (!dups.empty())
		ImGui::TextColored(ImVec4(1, .45f, .45f, 1), Tr("   duplicate name: %s", "   aynı ad: %s"), dups.front().c_str());
	else
		ImGui::TextColored(ImVec4(.5f, .9f, .5f, 1), Tr("   no problems", "   sorun yok"));
	if (!status_.empty())
	{
		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();
		if (statusError_)
			ImGui::TextColored(ImVec4(1, .7f, .3f, 1), "%s", status_.c_str());
		else
			ImGui::TextUnformatted(status_.c_str());
	}
}

void App::DrawModals()
{
	if (openUnsaved_) { ImGui::OpenPopup(Tr("Unsaved changes", "Kaydedilmemiş değişiklikler")); openUnsaved_ = false; }
	if (openWarnings_) { ImGui::OpenPopup(Tr("Warnings", "Uyarılar")); openWarnings_ = false; }
	if (openExportConfirm_) { ImGui::OpenPopup(Tr("Confirm export", "Export onayı")); openExportConfirm_ = false; }

	ImVec2 center = ImGui::GetMainViewport()->GetCenter();

	ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (ImGui::BeginPopupModal(Tr("Unsaved changes", "Kaydedilmemiş değişiklikler"), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::TextUnformatted(Tr("The project has unsaved changes.", "Projede kaydedilmemiş değişiklikler var."));
		if (ImGui::Button(Tr("Save", "Kaydet")))
		{
			ImGui::CloseCurrentPopup();
			if (Save(false))
				Run(pending_);
			pending_ = PendingAction::None;
		}
		ImGui::SameLine();
		if (ImGui::Button(Tr("Don't save", "Kaydetme")))
		{
			ImGui::CloseCurrentPopup();
			dirty_ = false;
			Run(pending_);
			pending_ = PendingAction::None;
		}
		ImGui::SameLine();
		if (ImGui::Button(Tr("Cancel", "İptal")))
		{
			ImGui::CloseCurrentPopup();
			pending_ = PendingAction::None;
		}
		ImGui::EndPopup();
	}

	ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (ImGui::BeginPopupModal(Tr("Warnings", "Uyarılar"), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		for (auto& w : warnings_)
			ImGui::BulletText("%s", w.c_str());
		if (ImGui::Button(Tr("OK", "Tamam")))
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}

	ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (ImGui::BeginPopupModal(Tr("Confirm export", "Export onayı"), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::TextUnformatted(exportConfirmText_.c_str());
		ImGui::TextUnformatted(Tr("Export anyway?", "Yine de export edilsin mi?"));
		if (ImGui::Button(Tr("Export", "Export et")))
		{
			ImGui::CloseCurrentPopup();
			Export(true);
		}
		ImGui::SameLine();
		if (ImGui::Button(Tr("Cancel", "Vazgeç")))
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
}

void App::Frame()
{
	if (g_closeRequested)
	{
		g_closeRequested = false;
		OnCloseRequested();
	}
	if (!g_dropped.empty())
	{
		auto files = std::move(g_dropped);
		g_dropped.clear();
		OnDropped(files);
	}

	HandleShortcuts();

	const ImGuiViewport* vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(vp->WorkPos);
	ImGui::SetNextWindowSize(vp->WorkSize);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
	ImGui::Begin("main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings);
	ImGui::PopStyleVar();

	DrawMenu();
	DrawToolbar();

	float fs = ImGui::GetFontSize();
	ImVec2 avail = ImGui::GetContentRegionAvail();
	float statusH = ImGui::GetFrameHeightWithSpacing();
	float bodyH = avail.y - statusH;
	float leftW = fs * 14.f, rightW = fs * 18.f;
	float spacing = ImGui::GetStyle().ItemSpacing.x;
	float centerW = std::max(100.f, avail.x - leftW - rightW - spacing * 2.f);

	DrawPieceList(leftW, bodyH);
	ImGui::SameLine();
	DrawCanvas(centerW, bodyH);
	ImGui::SameLine();
	DrawInspector(rightW, bodyH);
	DrawStatusBar();
	DrawModals();

	ImGui::End();

	textures_.Collect();
}

// ---------------------------------------------------------------------------
// Win32

static App* g_app = nullptr;

static LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
		return true;

	switch (msg)
	{
	case WM_SIZE:
		if (wParam == SIZE_MINIMIZED)
			return 0;
		g_resizeW = LOWORD(lParam);
		g_resizeH = HIWORD(lParam);
		return 0;
	case WM_DROPFILES:
	{
		HDROP drop = HDROP(wParam);
		UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
		for (UINT i = 0; i < n; ++i)
		{
			UINT len = DragQueryFileW(drop, i, nullptr, 0);
			std::wstring s(len, L'\0');
			DragQueryFileW(drop, i, &s[0], len + 1);
			g_dropped.push_back(fs::path(s));
		}
		DragFinish(drop);
		return 0;
	}
	case WM_CLOSE:
		g_closeRequested = true;
		return 0;
	case WM_SYSCOMMAND:
		if ((wParam & 0xfff0) == SC_KEYMENU)
			return 0;
		break;
	case WM_DESTROY:
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(hWnd, msg, wParam, lParam);
}

static void LoadFonts(float scale)
{
	ImGuiIO& io = ImGui::GetIO();
	static const ImWchar ranges[] = { 0x0020, 0x00FF, 0x0100, 0x017F, 0x2000, 0x206F, 0 };
	wchar_t winDir[MAX_PATH] = L"C:\\Windows";
	GetWindowsDirectoryW(winDir, MAX_PATH);
	fs::path font = fs::path(winDir) / L"Fonts" / L"segoeui.ttf";
	std::error_code ec;
	if (fs::exists(font, ec))
	{
		ImFontConfig cfg;
		cfg.OversampleH = 2;
		if (io.Fonts->AddFontFromFileTTF(ToUtf8(font).c_str(), 17.f * scale, &cfg, ranges))
			return;
	}
	ImFontConfig cfg;
	cfg.SizePixels = 13.f * scale;
	io.Fonts->AddFontDefault(&cfg);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int)
{
	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
	LoadSettings();
	ImGui_ImplWin32_EnableDpiAwareness();

	WNDCLASSEXW wc{ sizeof(wc), CS_CLASSDC, WndProc, 0, 0, hInstance, LoadIconW(hInstance, MAKEINTRESOURCEW(1)), LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"SubImageMaker", nullptr };
	RegisterClassExW(&wc);
	HWND hwnd = CreateWindowExW(WS_EX_ACCEPTFILES, wc.lpszClassName, L"SubImage Maker", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1500, 900, nullptr, nullptr, hInstance, nullptr);
	g_hwnd = hwnd;

	if (!CreateDeviceD3D(hwnd))
	{
		CleanupDeviceD3D();
		MessageBoxW(nullptr, TrW(L"Could not initialize Direct3D 11.", L"Direct3D 11 başlatılamadı."), L"SubImage Maker", MB_ICONERROR);
		return 1;
	}
	DragAcceptFiles(hwnd, TRUE);
	ShowWindow(hwnd, SW_SHOWMAXIMIZED);
	UpdateWindow(hwnd);

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	ImGui::StyleColorsDark();
	float scale = ImGui_ImplWin32_GetDpiScaleForHwnd(hwnd);
	ImGui::GetStyle().ScaleAllSizes(scale);
	LoadFonts(scale);

	ImGui_ImplWin32_Init(hwnd);
	ImGui_ImplDX11_Init(g_device, g_context);

	{
		App app;
		g_app = &app;
		std::wstring lastTitle;

		// Komut satırından verilen dosyalar (exe'nin üstüne sürükleme)
		int argc = 0;
		LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
		for (int i = 1; argv && i < argc; ++i)
			g_dropped.push_back(fs::path(argv[i]));
		if (argv)
			LocalFree(argv);

		bool done = false;
		while (!done)
		{
			MSG msg;
			while (PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE))
			{
				TranslateMessage(&msg);
				DispatchMessageW(&msg);
				if (msg.message == WM_QUIT)
					done = true;
			}
			if (done)
				break;

			if (g_resizeW != 0 && g_resizeH != 0)
			{
				CleanupRenderTarget();
				g_swapChain->ResizeBuffers(0, g_resizeW, g_resizeH, DXGI_FORMAT_UNKNOWN, 0);
				g_resizeW = g_resizeH = 0;
				CreateRenderTarget();
			}

			ImGui_ImplDX11_NewFrame();
			ImGui_ImplWin32_NewFrame();
			ImGui::NewFrame();
			app.Frame();
			ImGui::Render();

			const float clear[4] = { 0.1f, 0.1f, 0.11f, 1.f };
			g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
			g_context->ClearRenderTargetView(g_rtv, clear);
			ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
			g_swapChain->Present(1, 0);

			std::wstring title = app.Title();
			if (title != lastTitle)
			{
				SetWindowTextW(hwnd, title.c_str());
				lastTitle = title;
			}
			if (app.wantExit)
				DestroyWindow(hwnd);
		}
		g_app = nullptr;
	}

	ImGui_ImplDX11_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();
	CleanupDeviceD3D();
	DestroyWindow(hwnd);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	return 0;
}
