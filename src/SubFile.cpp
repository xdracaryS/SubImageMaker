#include "Lang.h"
#include "SubFile.h"
#include "Image.h"

#include <fstream>
#include <sstream>

bool WriteSub(const std::filesystem::path& path, const SubInfo& sub, std::string& err)
{
	std::ofstream f(path, std::ios::binary | std::ios::trunc);
	if (!f)
	{
		err = Tr("Could not write file: ", "Dosya yazılamadı: ") + ToUtf8(path);
		return false;
	}
	f << "title subImage\r\n"
	  << "version " << (sub.version == 1 ? "1.0" : "2.0") << "\r\n"
	  << "image \"" << sub.image << "\"\r\n"
	  << "left " << sub.left << "\r\n"
	  << "top " << sub.top << "\r\n"
	  << "right " << sub.right << "\r\n"
	  << "bottom " << sub.bottom << "\r\n";
	if (!f)
	{
		err = Tr("Could not write file: ", "Dosya yazılamadı: ") + ToUtf8(path);
		return false;
	}
	return true;
}

bool ReadSub(const std::filesystem::path& path, SubInfo& sub, std::string& err)
{
	std::ifstream f(path, std::ios::binary);
	if (!f)
	{
		err = Tr("Could not open file: ", "Dosya açılamadı: ") + ToUtf8(path);
		return false;
	}
	bool isSub = false, hasImage = false;
	int found = 0;
	std::string line;
	while (std::getline(f, line))
	{
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		std::istringstream ls(line);
		std::string key;
		if (!(ls >> key))
			continue;
		key = ToLower(key);
		if (key == "title")
		{
			std::string v;
			ls >> v;
			isSub = ToLower(v) == "subimage";
		}
		else if (key == "version")
		{
			std::string v;
			ls >> v;
			sub.version = (v == "1.0" || v == "1") ? 1 : 2;
		}
		else if (key == "image")
		{
			auto q0 = line.find('"');
			auto q1 = q0 == std::string::npos ? q0 : line.find('"', q0 + 1);
			if (q1 != std::string::npos)
				sub.image = line.substr(q0 + 1, q1 - q0 - 1);
			else
				ls >> sub.image;
			hasImage = !sub.image.empty();
		}
		else if (key == "left") { ls >> sub.left; ++found; }
		else if (key == "top") { ls >> sub.top; ++found; }
		else if (key == "right") { ls >> sub.right; ++found; }
		else if (key == "bottom") { ls >> sub.bottom; ++found; }
	}
	if (!isSub || !hasImage || found < 4)
	{
		err = Tr("Not a valid .sub: ", "Geçerli bir .sub değil: ") + ToUtf8(path);
		return false;
	}
	return true;
}
