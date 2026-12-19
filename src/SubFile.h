#pragma once
#include <filesystem>
#include <string>

// Metin2 .sub dosyası:
//   title subImage
//   version 2.0
//   image "atlas.dds"
//   left 0
//   top 0
//   right 64
//   bottom 32
// version 2.0: image yolu .sub dosyasının bulunduğu klasöre göredir.
// version 1.0: image yolu "D:/Ymir Work/UI/" klasörüne göredir.
struct SubInfo
{
	int version = 2;
	std::string image;
	int left = 0;
	int top = 0;
	int right = 0;
	int bottom = 0;
};

bool WriteSub(const std::filesystem::path& path, const SubInfo& sub, std::string& err);
bool ReadSub(const std::filesystem::path& path, SubInfo& sub, std::string& err);
