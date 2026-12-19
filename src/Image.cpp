#include "Lang.h"
#include "Image.h"
#include "DdsFile.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_WINDOWS_UTF8
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBIW_WINDOWS_UTF8
#include "stb_image_write.h"

Image Image::Crop(int x, int y, int cw, int ch) const
{
	Image out;
	out.Resize(cw, ch);
	for (int yy = 0; yy < ch; ++yy)
	{
		int sy = y + yy;
		if (sy < 0 || sy >= h)
			continue;
		for (int xx = 0; xx < cw; ++xx)
		{
			int sx = x + xx;
			if (sx < 0 || sx >= w)
				continue;
			memcpy(out.Px(xx, yy), Px(sx, sy), 4);
		}
	}
	return out;
}

void Image::Blit(const Image& src, int dx, int dy)
{
	for (int y = 0; y < src.h; ++y)
	{
		int ty = dy + y;
		if (ty < 0 || ty >= h)
			continue;
		int x0 = std::max(0, -dx);
		int x1 = std::min(src.w, w - dx);
		if (x1 <= x0)
			continue;
		memcpy(Px(dx + x0, ty), src.Px(x0, y), size_t(x1 - x0) * 4);
	}
}

bool Image::HasAlpha() const
{
	for (size_t i = 3; i < rgba.size(); i += 4)
		if (rgba[i] != 255)
			return true;
	return false;
}

std::string ToUtf8(const std::filesystem::path& p)
{
	auto s = p.u8string();
	return std::string(s.begin(), s.end());
}

std::filesystem::path FromUtf8(const std::string& s)
{
	return std::filesystem::u8path(s);
}

std::string ToLower(std::string s)
{
	for (auto& c : s)
		if (c >= 'A' && c <= 'Z')
			c = char(c - 'A' + 'a');
	return s;
}

bool LoadImageFile(const std::filesystem::path& path, Image& out, std::string& err)
{
	if (ToLower(ToUtf8(path.extension())) == ".dds")
		return LoadDds(path, out, err, nullptr);

	int w = 0, h = 0, n = 0;
	stbi_uc* data = stbi_load(ToUtf8(path).c_str(), &w, &h, &n, 4);
	if (!data)
	{
		err = Tr("Could not read image: ", "Resim okunamadı: ") + ToUtf8(path) + " (" + (stbi_failure_reason() ? stbi_failure_reason() : "?") + ")";
		return false;
	}
	out.w = w;
	out.h = h;
	out.rgba.assign(data, data + size_t(w) * h * 4);
	stbi_image_free(data);
	return true;
}

bool SavePng(const std::filesystem::path& path, const Image& img, std::string& err)
{
	if (!stbi_write_png(ToUtf8(path).c_str(), img.w, img.h, 4, img.rgba.data(), img.w * 4))
	{
		err = Tr("Could not write PNG: ", "PNG yazılamadı: ") + ToUtf8(path);
		return false;
	}
	return true;
}
