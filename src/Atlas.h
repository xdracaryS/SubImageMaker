#pragma once
#include "DdsFile.h"
#include "Image.h"

#include <filesystem>
#include <string>
#include <vector>

struct Piece
{
	int id = 0;
	std::string name;              // .sub dosya adı (uzantısız)
	std::filesystem::path source;  // kaynak resim (mutlak yol)
	ImagePtr image;
	int x = 0;
	int y = 0;
	bool locked = false;           // otomatik yerleştirmede yerinde kalır

	int W() const { return image ? image->w : 0; }
	int H() const { return image ? image->h : 0; }
};

struct Atlas
{
	int width = 1024;
	int height = 1024;
	DxtFormat format = DxtFormat::DXT5;
	int padding = 2;
	std::string imageName = "atlas";   // export edilen DDS adı (uzantısız)
	int subVersion = 2;                // 2: yol .sub klasörüne göre, 1: yol D:/Ymir Work/UI/'ye göre
	std::string imagePrefix;           // .sub içindeki image yolunun önüne eklenir (ör. "dragonsoul/")
	std::filesystem::path exportDir;   // boşsa export sırasında sorulur
	bool writePng = false;             // export sırasında PNG kopyası

	std::vector<Piece> pieces;
	int nextId = 1;

	Piece* Find(int id);
	const Piece* Find(int id) const;
	int IndexOf(int id) const;

	std::string UniqueName(const std::string& base, int ignoreId = 0) const;
	int AddPiece(const std::string& name, const std::filesystem::path& source, ImagePtr img);

	// Parçayı başka bir parçayla çakışmayan ilk boş yere koymaya çalışır.
	bool FindFreeSpot(int w, int h, int ignoreId, int& outX, int& outY) const;

	// MaxRects ile yerleştirir. Kilitli parçalar yerinde kalır.
	// fitSize: atlas için yeterli en küçük 2^n boyutu seçer (en fazla 4096).
	bool AutoPack(bool fitSize, std::string& err);

	bool Overlaps(const Piece& a, const Piece& b) const;
	bool OutOfBounds(const Piece& p) const;
	std::vector<int> ProblemIds() const;     // çakışan ya da taşan parçalar
	std::vector<std::string> DuplicateNames() const;
	float FillRatio() const;

	Image Compose() const;
	std::string SubImagePath() const;        // .sub içine yazılacak image değeri
	std::string ResolvedImagePath() const;   // client'ın açacağı yol (gösterim için)
};

// Kaynağı olmayan parçalar <proje>_parts klasörüne PNG olarak yazılır ve source güncellenir.
bool SaveProject(const std::filesystem::path& path, Atlas& atlas, std::string& err);
bool LoadProject(const std::filesystem::path& path, Atlas& atlas, std::vector<std::string>& warnings, std::string& err);

// atlas.dds + her parça için .sub yazar.
bool ExportAtlas(const Atlas& atlas, const std::filesystem::path& dir, int& subCount, std::string& err);

// Bir DDS dosyasını ve aynı klasörde ona işaret eden .sub dosyalarını parçalara ayırır.
bool ImportDdsWithSubs(const std::filesystem::path& ddsPath, Atlas& atlas, std::vector<std::string>& warnings, std::string& err);

bool IsValidPieceName(const std::string& name);
