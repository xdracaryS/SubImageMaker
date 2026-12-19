#include "Lang.h"
#include "Atlas.h"
#include "Json.h"
#include "SubFile.h"

#include <algorithm>
#include <climits>
#include <cstring>
#include <fstream>
#include <sstream>

Piece* Atlas::Find(int id)
{
	for (auto& p : pieces)
		if (p.id == id)
			return &p;
	return nullptr;
}

const Piece* Atlas::Find(int id) const
{
	for (auto& p : pieces)
		if (p.id == id)
			return &p;
	return nullptr;
}

int Atlas::IndexOf(int id) const
{
	for (size_t i = 0; i < pieces.size(); ++i)
		if (pieces[i].id == id)
			return int(i);
	return -1;
}

bool IsValidPieceName(const std::string& name)
{
	if (name.empty() || name == "." || name == "..")
		return false;
	for (char c : name)
		if (strchr("\\/:*?\"<>|", c) || (unsigned char)c < 0x20)
			return false;
	return true;
}

std::string Atlas::UniqueName(const std::string& base, int ignoreId) const
{
	std::string b = base.empty() ? "parca" : base;
	auto taken = [&](const std::string& n) {
		for (auto& p : pieces)
			if (p.id != ignoreId && ToLower(p.name) == ToLower(n))
				return true;
		return false;
	};
	if (!taken(b))
		return b;
	for (int i = 2;; ++i)
	{
		std::string n = b + "_" + std::to_string(i);
		if (!taken(n))
			return n;
	}
}

int Atlas::AddPiece(const std::string& name, const std::filesystem::path& source, ImagePtr img)
{
	Piece p;
	p.id = nextId++;
	p.name = UniqueName(name);
	p.source = source;
	p.image = std::move(img);
	int x = 0, y = 0;
	if (FindFreeSpot(p.W(), p.H(), 0, x, y))
	{
		p.x = x;
		p.y = y;
	}
	pieces.push_back(std::move(p));
	return pieces.back().id;
}

bool Atlas::Overlaps(const Piece& a, const Piece& b) const
{
	return a.x < b.x + b.W() && b.x < a.x + a.W() && a.y < b.y + b.H() && b.y < a.y + a.H();
}

bool Atlas::OutOfBounds(const Piece& p) const
{
	return p.x < 0 || p.y < 0 || p.x + p.W() > width || p.y + p.H() > height;
}

std::vector<int> Atlas::ProblemIds() const
{
	std::vector<int> ids;
	for (size_t i = 0; i < pieces.size(); ++i)
	{
		bool bad = OutOfBounds(pieces[i]);
		for (size_t j = 0; j < pieces.size() && !bad; ++j)
			if (i != j && Overlaps(pieces[i], pieces[j]))
				bad = true;
		if (bad)
			ids.push_back(pieces[i].id);
	}
	return ids;
}

std::vector<std::string> Atlas::DuplicateNames() const
{
	std::vector<std::string> names, dups;
	for (auto& p : pieces)
	{
		std::string n = ToLower(p.name);
		if (std::find(names.begin(), names.end(), n) != names.end())
		{
			if (std::find(dups.begin(), dups.end(), p.name) == dups.end())
				dups.push_back(p.name);
		}
		else
			names.push_back(n);
	}
	return dups;
}

float Atlas::FillRatio() const
{
	if (width <= 0 || height <= 0)
		return 0.f;
	double used = 0;
	for (auto& p : pieces)
		used += double(p.W()) * p.H();
	return float(used / (double(width) * height));
}

bool Atlas::FindFreeSpot(int w, int h, int ignoreId, int& outX, int& outY) const
{
	int pw = w + padding, ph = h + padding;
	// Aday noktalar: (0,0) ve her parçanın sağ/alt kenarı
	std::vector<int> xs{ 0 }, ys{ 0 };
	for (auto& p : pieces)
	{
		if (p.id == ignoreId)
			continue;
		xs.push_back(p.x + p.W() + padding);
		ys.push_back(p.y + p.H() + padding);
	}
	std::sort(xs.begin(), xs.end());
	std::sort(ys.begin(), ys.end());
	for (int y : ys)
		for (int x : xs)
		{
			if (x + w > width || y + h > height)
				continue;
			bool ok = true;
			for (auto& p : pieces)
			{
				if (p.id == ignoreId)
					continue;
				if (x < p.x + p.W() + padding && p.x < x + pw && y < p.y + p.H() + padding && p.y < y + ph)
				{
					ok = false;
					break;
				}
			}
			if (ok)
			{
				outX = x;
				outY = y;
				return true;
			}
		}
	return false;
}

namespace
{
	struct Rect
	{
		int x, y, w, h;
	};

	bool Contains(const Rect& a, const Rect& b)
	{
		return b.x >= a.x && b.y >= a.y && b.x + b.w <= a.x + a.w && b.y + b.h <= a.y + a.h;
	}

	class MaxRects
	{
	public:
		MaxRects(int w, int h) { free_.push_back({ 0, 0, w, h }); }

		void Occupy(const Rect& used)
		{
			std::vector<Rect> next;
			for (auto& f : free_)
			{
				if (used.x >= f.x + f.w || used.x + used.w <= f.x || used.y >= f.y + f.h || used.y + used.h <= f.y)
				{
					next.push_back(f);
					continue;
				}
				if (used.x > f.x)
					next.push_back({ f.x, f.y, used.x - f.x, f.h });
				if (used.x + used.w < f.x + f.w)
					next.push_back({ used.x + used.w, f.y, f.x + f.w - used.x - used.w, f.h });
				if (used.y > f.y)
					next.push_back({ f.x, f.y, f.w, used.y - f.y });
				if (used.y + used.h < f.y + f.h)
					next.push_back({ f.x, used.y + used.h, f.w, f.y + f.h - used.y - used.h });
			}
			// içerilenleri at
			free_.clear();
			for (size_t i = 0; i < next.size(); ++i)
			{
				bool contained = false;
				for (size_t j = 0; j < next.size() && !contained; ++j)
				{
					if (i == j)
						continue;
					if (Contains(next[j], next[i]) && !(Contains(next[i], next[j]) && j > i))
						contained = true;
				}
				if (!contained)
					free_.push_back(next[i]);
			}
		}

		// Best short side fit
		bool Insert(int w, int h, int& x, int& y)
		{
			int bestShort = INT_MAX, bestLong = INT_MAX;
			bool found = false;
			for (auto& f : free_)
			{
				if (f.w >= w && f.h >= h)
				{
					int ls = std::min(f.w - w, f.h - h), ll = std::max(f.w - w, f.h - h);
					if (ls < bestShort || (ls == bestShort && ll < bestLong))
					{
						bestShort = ls;
						bestLong = ll;
						x = f.x;
						y = f.y;
						found = true;
					}
				}
			}
			if (found)
				Occupy({ x, y, w, h });
			return found;
		}

	private:
		std::vector<Rect> free_;
	};

	bool TryPack(const Atlas& atlas, int aw, int ah, std::vector<std::pair<int, int>>& outPos)
	{
		int pad = atlas.padding;
		// Kenardaki parçaların sağ/alt boşluğu taşmasın diye alanı padding kadar genişletiyoruz.
		MaxRects mr(aw + pad, ah + pad);
		outPos.assign(atlas.pieces.size(), { 0, 0 });

		for (size_t i = 0; i < atlas.pieces.size(); ++i)
		{
			auto& p = atlas.pieces[i];
			if (!p.locked)
				continue;
			if (p.x < 0 || p.y < 0 || p.x + p.W() > aw || p.y + p.H() > ah)
				return false;
			mr.Occupy({ p.x, p.y, p.W() + pad, p.H() + pad });
			outPos[i] = { p.x, p.y };
		}

		std::vector<size_t> order;
		for (size_t i = 0; i < atlas.pieces.size(); ++i)
			if (!atlas.pieces[i].locked)
				order.push_back(i);
		std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
			auto& pa = atlas.pieces[a];
			auto& pb = atlas.pieces[b];
			int ma = std::max(pa.W(), pa.H()), mb = std::max(pb.W(), pb.H());
			if (ma != mb)
				return ma > mb;
			return pa.W() * pa.H() > pb.W() * pb.H();
		});

		for (size_t i : order)
		{
			auto& p = atlas.pieces[i];
			int x, y;
			if (!mr.Insert(p.W() + pad, p.H() + pad, x, y))
				return false;
			outPos[i] = { x, y };
		}
		return true;
	}
}

bool Atlas::AutoPack(bool fitSize, std::string& err)
{
	std::vector<std::pair<int, int>> pos;
	if (!fitSize)
	{
		if (!TryPack(*this, width, height, pos))
		{
			err = Tr("Pieces do not fit into the ", "Parçalar ") + std::to_string(width) + "x" + std::to_string(height) + Tr(" atlas.", " atlasa sığmıyor.");
			return false;
		}
	}
	else
	{
		double area = 0;
		for (auto& p : pieces)
			area += double(p.W() + padding) * (p.H() + padding);
		std::vector<std::pair<int, int>> sizes;
		for (int w = 16; w <= 4096; w *= 2)
			for (int h = 16; h <= 4096; h *= 2)
				if (double(w) * h >= area && w >= h / 2 && h >= w / 2)
					sizes.push_back({ w, h });
		std::sort(sizes.begin(), sizes.end(), [](auto& a, auto& b) {
			long long aa = (long long)a.first * a.second, bb = (long long)b.first * b.second;
			if (aa != bb)
				return aa < bb;
			return a.first > b.first; // eşit alan: genişi önce
		});
		bool ok = false;
		for (auto& s : sizes)
			if (TryPack(*this, s.first, s.second, pos))
			{
				width = s.first;
				height = s.second;
				ok = true;
				break;
			}
		if (!ok)
		{
			err = Tr("Pieces do not fit even into a 4096x4096 atlas.", "Parçalar 4096x4096 atlasa bile sığmıyor.");
			return false;
		}
	}
	for (size_t i = 0; i < pieces.size(); ++i)
	{
		pieces[i].x = pos[i].first;
		pieces[i].y = pos[i].second;
	}
	return true;
}

Image Atlas::Compose() const
{
	Image img;
	img.Resize(width, height);
	for (auto& p : pieces)
		if (p.image)
			img.Blit(*p.image, p.x, p.y);
	return img;
}

std::string Atlas::SubImagePath() const
{
	std::string prefix = imagePrefix;
	if (!prefix.empty() && prefix.back() != '/' && prefix.back() != '\\')
		prefix += '/';
	return prefix + imageName + ".dds";
}

std::string Atlas::ResolvedImagePath() const
{
	// GrpSubImage.cpp: 1.0 -> "D:/Ymir Work/UI/" + image, 2.0 -> <.sub klasörü> + image
	return (subVersion == 1 ? std::string("d:/ymir work/ui/") : std::string("<.sub>/")) + SubImagePath();
}

// ---------------------------------------------------------------------------
// Proje dosyası

static std::string RelOrAbs(const std::filesystem::path& p, const std::filesystem::path& base)
{
	if (p.empty())
		return {};
	std::error_code ec;
	auto rel = std::filesystem::relative(p, base, ec);
	if (!ec && !rel.empty())
	{
		auto g = rel.generic_u8string();
		return std::string(g.begin(), g.end());
	}
	auto g = p.generic_u8string();
	return std::string(g.begin(), g.end());
}

bool SaveProject(const std::filesystem::path& path, Atlas& a, std::string& err)
{
	auto base = path.parent_path();

	// Kaynak dosyası olmayan parçaları (DDS'ten içe aktarılanlar) proje yanına PNG olarak koy.
	for (auto& p : a.pieces)
	{
		if (!p.source.empty() && ToLower(ToUtf8(p.source.extension())) != ".sub")
			continue;
		auto dir = base / FromUtf8(ToUtf8(path.stem()) + "_parts");
		std::error_code ec;
		std::filesystem::create_directories(dir, ec);
		auto png = dir / FromUtf8(p.name + ".png");
		if (!SavePng(png, *p.image, err))
			return false;
		p.source = png;
	}
	std::ostringstream o;
	o << "{\n";
	o << "  \"version\": 1,\n";
	o << "  \"width\": " << a.width << ",\n";
	o << "  \"height\": " << a.height << ",\n";
	o << "  \"format\": " << JsonEscape(DxtFormatName(a.format)) << ",\n";
	o << "  \"padding\": " << a.padding << ",\n";
	o << "  \"imageName\": " << JsonEscape(a.imageName) << ",\n";
	o << "  \"subVersion\": " << a.subVersion << ",\n";
	o << "  \"imagePrefix\": " << JsonEscape(a.imagePrefix) << ",\n";
	o << "  \"exportDir\": " << JsonEscape(RelOrAbs(a.exportDir, base)) << ",\n";
	o << "  \"writePng\": " << (a.writePng ? "true" : "false") << ",\n";
	o << "  \"pieces\": [";
	for (size_t i = 0; i < a.pieces.size(); ++i)
	{
		auto& p = a.pieces[i];
		o << (i ? ",\n" : "\n");
		o << "    { \"name\": " << JsonEscape(p.name)
		  << ", \"source\": " << JsonEscape(RelOrAbs(p.source, base))
		  << ", \"x\": " << p.x << ", \"y\": " << p.y
		  << ", \"w\": " << p.W() << ", \"h\": " << p.H()
		  << ", \"locked\": " << (p.locked ? "true" : "false") << " }";
	}
	o << "\n  ]\n}\n";

	std::ofstream f(path, std::ios::binary | std::ios::trunc);
	if (!f)
	{
		err = Tr("Could not write project: ", "Proje yazılamadı: ") + ToUtf8(path);
		return false;
	}
	std::string s = o.str();
	f.write(s.data(), std::streamsize(s.size()));
	if (!f)
	{
		err = Tr("Could not write project: ", "Proje yazılamadı: ") + ToUtf8(path);
		return false;
	}
	return true;
}

static std::filesystem::path Resolve(const std::string& s, const std::filesystem::path& base)
{
	if (s.empty())
		return {};
	auto p = FromUtf8(s);
	if (p.is_relative())
		p = base / p;
	return p.lexically_normal();
}

bool LoadProject(const std::filesystem::path& path, Atlas& out, std::vector<std::string>& warnings, std::string& err)
{
	std::ifstream f(path, std::ios::binary);
	if (!f)
	{
		err = Tr("Could not open project: ", "Proje açılamadı: ") + ToUtf8(path);
		return false;
	}
	std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	JsonValue root;
	if (!JsonParse(text, root, err))
		return false;
	if (root.type != JsonValue::Type::Object)
	{
		err = Tr("Invalid project file.", "Geçersiz proje dosyası.");
		return false;
	}

	auto base = path.parent_path();
	Atlas a;
	a.width = int(root.Num("width", 1024));
	a.height = int(root.Num("height", 1024));
	std::string fmt = root.Str("format", "DXT5");
	a.format = fmt == "DXT1" ? DxtFormat::DXT1 : fmt == "DXT3" ? DxtFormat::DXT3 : DxtFormat::DXT5;
	a.padding = int(root.Num("padding", 2));
	a.imageName = root.Str("imageName", "atlas");
	a.subVersion = int(root.Num("subVersion", 2)) == 1 ? 1 : 2;
	a.imagePrefix = root.Str("imagePrefix", "");
	a.exportDir = Resolve(root.Str("exportDir", ""), base);
	a.writePng = root.Bool("writePng", false);

	// Kaynağı bulunamayan parçalar için daha önce export edilmiş DDS'ten kesmeyi dene.
	Image exported;
	bool exportedTried = false;

	auto pieces = root.Get("pieces");
	if (pieces && pieces->type == JsonValue::Type::Array)
	{
		for (auto& pv : pieces->arr)
		{
			Piece p;
			p.id = a.nextId++;
			p.name = pv.Str("name", "parca");
			p.source = Resolve(pv.Str("source", ""), base);
			p.x = int(pv.Num("x", 0));
			p.y = int(pv.Num("y", 0));
			p.locked = pv.Bool("locked", false);
			int w = int(pv.Num("w", 0)), h = int(pv.Num("h", 0));

			auto img = std::make_shared<Image>();
			std::string e;
			if (p.source.empty() || !LoadImageFile(p.source, *img, e))
			{
				if (!exportedTried)
				{
					exportedTried = true;
					std::string e2;
					if (!a.exportDir.empty())
						LoadDds(a.exportDir / FromUtf8(a.imageName + ".dds"), exported, e2, nullptr);
				}
				if (!exported.Empty() && w > 0 && h > 0)
				{
					*img = exported.Crop(p.x, p.y, w, h);
					warnings.push_back(p.name + Tr(": source not found, cropped from the exported DDS.", ": kaynak bulunamadı, export edilmiş DDS'ten kesildi."));
				}
				else
				{
					img->Resize(std::max(1, w), std::max(1, h));
					for (int i = 0; i < img->w * img->h; ++i)
					{
						uint8_t* px = &img->rgba[size_t(i) * 4];
						px[0] = 255; px[1] = 0; px[2] = 255; px[3] = 255;
					}
					warnings.push_back(p.name + Tr(": source not found (", ": kaynak bulunamadı (") + ToUtf8(p.source) + ").");
				}
			}
			p.image = img;
			a.pieces.push_back(std::move(p));
		}
	}
	out = std::move(a);
	return true;
}

// ---------------------------------------------------------------------------
// Export / Import

bool ExportAtlas(const Atlas& a, const std::filesystem::path& dir, int& subCount, std::string& err)
{
	subCount = 0;
	if (!IsValidPieceName(a.imageName))
	{
		err = Tr("Invalid DDS name: ", "DDS adı geçersiz: ") + a.imageName;
		return false;
	}
	for (auto& p : a.pieces)
		if (!IsValidPieceName(p.name))
		{
			err = Tr("Invalid piece name: ", "Parça adı geçersiz: ") + p.name;
			return false;
		}
	auto dups = a.DuplicateNames();
	if (!dups.empty())
	{
		err = Tr("More than one piece has the same name: ", "Aynı isimde birden çok parça var: ") + dups.front();
		return false;
	}

	std::error_code ec;
	std::filesystem::create_directories(dir, ec);

	Image img = a.Compose();
	if (!SaveDds(dir / FromUtf8(a.imageName + ".dds"), img, a.format, err))
		return false;
	if (a.writePng && !SavePng(dir / FromUtf8(a.imageName + ".png"), img, err))
		return false;

	for (auto& p : a.pieces)
	{
		SubInfo s;
		s.version = a.subVersion;
		s.image = a.SubImagePath();
		s.left = p.x;
		s.top = p.y;
		s.right = p.x + p.W();
		s.bottom = p.y + p.H();
		if (!WriteSub(dir / FromUtf8(p.name + ".sub"), s, err))
			return false;
		++subCount;
	}
	return true;
}

static std::string FileNameOf(const std::string& imagePath)
{
	auto pos = imagePath.find_last_of("/\\");
	return pos == std::string::npos ? imagePath : imagePath.substr(pos + 1);
}

bool ImportDdsWithSubs(const std::filesystem::path& ddsPath, Atlas& out, std::vector<std::string>& warnings, std::string& err)
{
	Image dds;
	DxtFormat fmt = DxtFormat::DXT5;
	if (!LoadDds(ddsPath, dds, err, &fmt))
		return false;

	Atlas a;
	a.width = dds.w;
	a.height = dds.h;
	a.format = fmt;
	a.padding = 0;
	a.imageName = ToUtf8(ddsPath.stem());
	a.exportDir = ddsPath.parent_path();

	std::string ddsName = ToLower(ToUtf8(ddsPath.filename()));
	std::vector<std::filesystem::path> subs;
	std::error_code ec;
	for (auto& e : std::filesystem::directory_iterator(ddsPath.parent_path(), ec))
		if (e.is_regular_file() && ToLower(ToUtf8(e.path().extension())) == ".sub")
			subs.push_back(e.path());
	std::sort(subs.begin(), subs.end());

	bool prefixSet = false;
	for (auto& sp : subs)
	{
		SubInfo s;
		std::string e;
		if (!ReadSub(sp, s, e))
		{
			warnings.push_back(e);
			continue;
		}
		if (ToLower(FileNameOf(s.image)) != ddsName)
			continue;
		if (!prefixSet)
		{
			a.subVersion = s.version;
			auto pos = s.image.find_last_of("/\\");
			if (pos != std::string::npos)
				a.imagePrefix = s.image.substr(0, pos + 1);
			prefixSet = true;
		}
		int w = s.right - s.left, h = s.bottom - s.top;
		if (w <= 0 || h <= 0)
		{
			warnings.push_back(ToUtf8(sp.filename()) + Tr(": empty rectangle, skipped.", ": boş dikdörtgen, atlandı."));
			continue;
		}
		Piece p;
		p.id = a.nextId++;
		p.name = a.UniqueName(ToUtf8(sp.stem()));
		p.source.clear();
		p.x = s.left;
		p.y = s.top;
		p.image = std::make_shared<Image>(dds.Crop(s.left, s.top, w, h));
		a.pieces.push_back(std::move(p));
	}

	if (a.pieces.empty())
	{
		warnings.push_back(Tr("No .sub file points to this DDS; the whole image was added as one piece.", "Bu DDS'e işaret eden .sub bulunamadı; tüm resim tek parça olarak eklendi."));
		Piece p;
		p.id = a.nextId++;
		p.name = a.imageName;
		p.image = std::make_shared<Image>(dds);
		a.pieces.push_back(std::move(p));
	}
	out = std::move(a);
	return true;
}
