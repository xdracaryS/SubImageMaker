#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

// RGBA8, satır satır (üstten alta).
struct Image
{
	int w = 0;
	int h = 0;
	std::vector<uint8_t> rgba;

	bool Empty() const { return w <= 0 || h <= 0; }
	void Resize(int nw, int nh) { w = nw; h = nh; rgba.assign(size_t(nw) * nh * 4, 0); }
	uint8_t* Px(int x, int y) { return &rgba[(size_t(y) * w + x) * 4]; }
	const uint8_t* Px(int x, int y) const { return &rgba[(size_t(y) * w + x) * 4]; }

	Image Crop(int x, int y, int cw, int ch) const;
	void Blit(const Image& src, int dx, int dy);
	bool HasAlpha() const;
};

using ImagePtr = std::shared_ptr<const Image>;

// PNG, TGA, BMP, JPG (stb_image) ve DDS (DXT1/3/5, 24/32 bit).
bool LoadImageFile(const std::filesystem::path& path, Image& out, std::string& err);
bool SavePng(const std::filesystem::path& path, const Image& img, std::string& err);

std::string ToUtf8(const std::filesystem::path& p);
std::filesystem::path FromUtf8(const std::string& s);
std::string ToLower(std::string s);
