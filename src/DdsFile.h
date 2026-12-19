#pragma once
#include "Image.h"

enum class DxtFormat
{
	DXT1,
	DXT3,
	DXT5,
};

const char* DxtFormatName(DxtFormat f);

// Metin2 client'ının (EterImageLib/DXTCImage) okuduğu biçimde yazar:
// DDSD_LINEARSIZE, mipmap yok, tek seviye DXT1/3/5. Genişlik ve yükseklik 4'ün katı olmalı.
bool SaveDds(const std::filesystem::path& path, const Image& img, DxtFormat fmt, std::string& err);

// DXT1/2/3/4/5 ve sıkıştırılmamış 24/32 bit DDS okur (sadece ilk seviye).
bool LoadDds(const std::filesystem::path& path, Image& out, std::string& err, DxtFormat* fmtOut);

// Bir resmi DXT ile sıkıştırıp geri açar (önizleme için).
Image DxtRoundTrip(const Image& img, DxtFormat fmt);
