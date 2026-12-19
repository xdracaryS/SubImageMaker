#include "Lang.h"
#include "DdsFile.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>

#define STB_DXT_IMPLEMENTATION
#include "stb_dxt.h"

namespace
{
	constexpr uint32_t DDSD_CAPS = 0x1;
	constexpr uint32_t DDSD_HEIGHT = 0x2;
	constexpr uint32_t DDSD_WIDTH = 0x4;
	constexpr uint32_t DDSD_PIXELFORMAT = 0x1000;
	constexpr uint32_t DDSD_LINEARSIZE = 0x80000;
	constexpr uint32_t DDPF_ALPHAPIXELS = 0x1;
	constexpr uint32_t DDPF_FOURCC = 0x4;
	constexpr uint32_t DDPF_RGB = 0x40;
	constexpr uint32_t DDSCAPS_TEXTURE = 0x1000;

	constexpr uint32_t FourCC(char a, char b, char c, char d)
	{
		return uint32_t(uint8_t(a)) | (uint32_t(uint8_t(b)) << 8) | (uint32_t(uint8_t(c)) << 16) | (uint32_t(uint8_t(d)) << 24);
	}

#pragma pack(push, 1)
	struct DdsPixelFormat
	{
		uint32_t size, flags, fourCC, rgbBitCount, rMask, gMask, bMask, aMask;
	};
	struct DdsHeader
	{
		uint32_t size, flags, height, width, linearSize, depth, mipMapCount;
		uint32_t reserved1[11];
		DdsPixelFormat pf;
		uint32_t caps, caps2, caps3, caps4, reserved2;
	};
#pragma pack(pop)
	static_assert(sizeof(DdsHeader) == 124, "DDS header 124 byte olmalı");

	int BlockBytes(DxtFormat f) { return f == DxtFormat::DXT1 ? 8 : 16; }

	void FetchBlock(const Image& img, int bx, int by, uint8_t block[64])
	{
		for (int y = 0; y < 4; ++y)
			for (int x = 0; x < 4; ++x)
			{
				int sx = std::min(bx * 4 + x, img.w - 1);
				int sy = std::min(by * 4 + y, img.h - 1);
				memcpy(block + (y * 4 + x) * 4, img.Px(sx, sy), 4);
			}
	}

	void EncodeBlock(uint8_t* dst, const uint8_t block[64], DxtFormat fmt)
	{
		switch (fmt)
		{
		case DxtFormat::DXT1:
			stb_compress_dxt_block(dst, block, 0, STB_DXT_HIGHQUAL);
			break;
		case DxtFormat::DXT3:
			// 4 bit açık alfa, sonra renk bloğu
			for (int i = 0; i < 8; ++i)
			{
				int a0 = (block[(i * 2) * 4 + 3] * 15 + 127) / 255;
				int a1 = (block[(i * 2 + 1) * 4 + 3] * 15 + 127) / 255;
				dst[i] = uint8_t(a0 | (a1 << 4));
			}
			stb_compress_dxt_block(dst + 8, block, 0, STB_DXT_HIGHQUAL);
			break;
		case DxtFormat::DXT5:
			stb_compress_dxt_block(dst, block, 1, STB_DXT_HIGHQUAL);
			break;
		}
	}

	void Expand565(uint16_t c, int out[3])
	{
		int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
		out[0] = (r << 3) | (r >> 2);
		out[1] = (g << 2) | (g >> 4);
		out[2] = (b << 3) | (b >> 2);
	}

	// Renk bloğunu çözer. dxt1Mode: c0<=c1 ise 3 renk + şeffaf.
	void DecodeColor(const uint8_t* src, uint8_t out[64], bool dxt1Mode)
	{
		uint16_t c0 = uint16_t(src[0] | (src[1] << 8));
		uint16_t c1 = uint16_t(src[2] | (src[3] << 8));
		int p[4][4];
		Expand565(c0, p[0]);
		Expand565(c1, p[1]);
		p[0][3] = p[1][3] = 255;
		if (!dxt1Mode || c0 > c1)
		{
			for (int k = 0; k < 3; ++k)
			{
				p[2][k] = (2 * p[0][k] + p[1][k]) / 3;
				p[3][k] = (p[0][k] + 2 * p[1][k]) / 3;
			}
			p[2][3] = p[3][3] = 255;
		}
		else
		{
			for (int k = 0; k < 3; ++k)
			{
				p[2][k] = (p[0][k] + p[1][k]) / 2;
				p[3][k] = 0;
			}
			p[2][3] = 255;
			p[3][3] = 0;
		}
		uint32_t bits = uint32_t(src[4]) | (uint32_t(src[5]) << 8) | (uint32_t(src[6]) << 16) | (uint32_t(src[7]) << 24);
		for (int i = 0; i < 16; ++i)
		{
			int idx = (bits >> (i * 2)) & 3;
			for (int k = 0; k < 4; ++k)
				out[i * 4 + k] = uint8_t(p[idx][k]);
		}
	}

	void DecodeAlphaExplicit(const uint8_t* src, uint8_t out[64])
	{
		for (int i = 0; i < 16; ++i)
		{
			int a = (src[i / 2] >> ((i & 1) * 4)) & 15;
			out[i * 4 + 3] = uint8_t(a * 17);
		}
	}

	void DecodeAlphaInterp(const uint8_t* src, uint8_t out[64])
	{
		int a[8];
		a[0] = src[0];
		a[1] = src[1];
		if (a[0] > a[1])
			for (int i = 1; i < 7; ++i)
				a[i + 1] = ((7 - i) * a[0] + i * a[1]) / 7;
		else
		{
			for (int i = 1; i < 5; ++i)
				a[i + 1] = ((5 - i) * a[0] + i * a[1]) / 5;
			a[6] = 0;
			a[7] = 255;
		}
		uint64_t bits = 0;
		for (int i = 0; i < 6; ++i)
			bits |= uint64_t(src[2 + i]) << (8 * i);
		for (int i = 0; i < 16; ++i)
			out[i * 4 + 3] = uint8_t(a[(bits >> (3 * i)) & 7]);
	}

	void DecodeBlock(const uint8_t* src, DxtFormat fmt, uint8_t out[64])
	{
		switch (fmt)
		{
		case DxtFormat::DXT1:
			DecodeColor(src, out, true);
			break;
		case DxtFormat::DXT3:
			DecodeColor(src + 8, out, false);
			DecodeAlphaExplicit(src, out);
			break;
		case DxtFormat::DXT5:
			DecodeColor(src + 8, out, false);
			DecodeAlphaInterp(src, out);
			break;
		}
	}

	void StoreBlock(Image& img, int bx, int by, const uint8_t block[64])
	{
		for (int y = 0; y < 4; ++y)
			for (int x = 0; x < 4; ++x)
			{
				int dx = bx * 4 + x, dy = by * 4 + y;
				if (dx < img.w && dy < img.h)
					memcpy(img.Px(dx, dy), block + (y * 4 + x) * 4, 4);
			}
	}

	std::vector<uint8_t> Compress(const Image& img, DxtFormat fmt)
	{
		int bw = (img.w + 3) / 4, bh = (img.h + 3) / 4;
		std::vector<uint8_t> data(size_t(bw) * bh * BlockBytes(fmt));
		uint8_t block[64];
		uint8_t* dst = data.data();
		for (int by = 0; by < bh; ++by)
			for (int bx = 0; bx < bw; ++bx)
			{
				FetchBlock(img, bx, by, block);
				EncodeBlock(dst, block, fmt);
				dst += BlockBytes(fmt);
			}
		return data;
	}

	void Decompress(const uint8_t* data, Image& img, DxtFormat fmt)
	{
		int bw = (img.w + 3) / 4, bh = (img.h + 3) / 4;
		uint8_t block[64];
		for (int by = 0; by < bh; ++by)
			for (int bx = 0; bx < bw; ++bx)
			{
				DecodeBlock(data, fmt, block);
				StoreBlock(img, bx, by, block);
				data += BlockBytes(fmt);
			}
	}

	int MaskShift(uint32_t m)
	{
		if (!m)
			return 0;
		int s = 0;
		while (!(m & 1)) { m >>= 1; ++s; }
		return s;
	}

	uint8_t MaskValue(uint32_t px, uint32_t mask)
	{
		if (!mask)
			return 255;
		int s = MaskShift(mask);
		uint32_t m = mask >> s;
		uint32_t v = (px & mask) >> s;
		return uint8_t(v * 255 / m);
	}
}

const char* DxtFormatName(DxtFormat f)
{
	switch (f)
	{
	case DxtFormat::DXT1: return "DXT1";
	case DxtFormat::DXT3: return "DXT3";
	case DxtFormat::DXT5: return "DXT5";
	}
	return "?";
}

bool SaveDds(const std::filesystem::path& path, const Image& img, DxtFormat fmt, std::string& err)
{
	if (img.Empty() || img.w % 4 || img.h % 4)
	{
		err = Tr("DDS size must be a multiple of 4.", "DDS boyutu 4'ün katı olmalı.");
		return false;
	}
	std::vector<uint8_t> data = Compress(img, fmt);

	DdsHeader h{};
	h.size = sizeof(DdsHeader);
	h.flags = DDSD_CAPS | DDSD_HEIGHT | DDSD_WIDTH | DDSD_PIXELFORMAT | DDSD_LINEARSIZE;
	h.height = uint32_t(img.h);
	h.width = uint32_t(img.w);
	h.linearSize = uint32_t(data.size());
	h.pf.size = sizeof(DdsPixelFormat);
	h.pf.flags = DDPF_FOURCC;
	h.pf.fourCC = fmt == DxtFormat::DXT1 ? FourCC('D', 'X', 'T', '1') : fmt == DxtFormat::DXT3 ? FourCC('D', 'X', 'T', '3') : FourCC('D', 'X', 'T', '5');
	h.caps = DDSCAPS_TEXTURE;

	std::ofstream f(path, std::ios::binary | std::ios::trunc);
	if (!f)
	{
		err = Tr("Could not write file: ", "Dosya yazılamadı: ") + ToUtf8(path);
		return false;
	}
	f.write("DDS ", 4);
	f.write(reinterpret_cast<const char*>(&h), sizeof(h));
	f.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
	if (!f)
	{
		err = Tr("Could not write file: ", "Dosya yazılamadı: ") + ToUtf8(path);
		return false;
	}
	return true;
}

bool LoadDds(const std::filesystem::path& path, Image& out, std::string& err, DxtFormat* fmtOut)
{
	std::ifstream f(path, std::ios::binary);
	if (!f)
	{
		err = Tr("Could not open file: ", "Dosya açılamadı: ") + ToUtf8(path);
		return false;
	}
	std::vector<uint8_t> buf((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	if (buf.size() < 4 + sizeof(DdsHeader) || memcmp(buf.data(), "DDS ", 4) != 0)
	{
		err = Tr("Not a valid DDS: ", "Geçerli bir DDS değil: ") + ToUtf8(path);
		return false;
	}
	DdsHeader h;
	memcpy(&h, buf.data() + 4, sizeof(h));
	const uint8_t* data = buf.data() + 4 + sizeof(DdsHeader);
	size_t avail = buf.size() - 4 - sizeof(DdsHeader);
	if (h.width == 0 || h.height == 0 || h.width > 16384 || h.height > 16384)
	{
		err = Tr("Invalid DDS size: ", "DDS boyutu geçersiz: ") + ToUtf8(path);
		return false;
	}

	out.Resize(int(h.width), int(h.height));

	if (h.pf.flags & DDPF_FOURCC)
	{
		DxtFormat fmt;
		uint32_t cc = h.pf.fourCC;
		if (cc == FourCC('D', 'X', 'T', '1'))
			fmt = DxtFormat::DXT1;
		else if (cc == FourCC('D', 'X', 'T', '2') || cc == FourCC('D', 'X', 'T', '3'))
			fmt = DxtFormat::DXT3;
		else if (cc == FourCC('D', 'X', 'T', '4') || cc == FourCC('D', 'X', 'T', '5'))
			fmt = DxtFormat::DXT5;
		else
		{
			err = Tr("Unsupported DDS format (DXT1/3/5 only): ", "Desteklenmeyen DDS formatı (sadece DXT1/3/5): ") + ToUtf8(path);
			return false;
		}
		size_t need = size_t((h.width + 3) / 4) * ((h.height + 3) / 4) * BlockBytes(fmt);
		if (avail < need)
		{
			err = Tr("DDS data is truncated: ", "DDS verisi eksik: ") + ToUtf8(path);
			return false;
		}
		Decompress(data, out, fmt);
		if (fmtOut)
			*fmtOut = fmt;
		return true;
	}

	if ((h.pf.flags & DDPF_RGB) && (h.pf.rgbBitCount == 32 || h.pf.rgbBitCount == 24))
	{
		int bpp = int(h.pf.rgbBitCount / 8);
		size_t pitch = size_t(h.width) * bpp;
		if (avail < pitch * h.height)
		{
			err = Tr("DDS data is truncated: ", "DDS verisi eksik: ") + ToUtf8(path);
			return false;
		}
		uint32_t aMask = (h.pf.flags & DDPF_ALPHAPIXELS) ? h.pf.aMask : 0;
		for (uint32_t y = 0; y < h.height; ++y)
			for (uint32_t x = 0; x < h.width; ++x)
			{
				const uint8_t* s = data + y * pitch + size_t(x) * bpp;
				uint32_t px = uint32_t(s[0]) | (uint32_t(s[1]) << 8) | (uint32_t(s[2]) << 16) | (bpp == 4 ? uint32_t(s[3]) << 24 : 0);
				uint8_t* d = out.Px(int(x), int(y));
				d[0] = MaskValue(px, h.pf.rMask);
				d[1] = MaskValue(px, h.pf.gMask);
				d[2] = MaskValue(px, h.pf.bMask);
				d[3] = aMask ? MaskValue(px, aMask) : 255;
			}
		if (fmtOut)
			*fmtOut = DxtFormat::DXT5;
		return true;
	}

	err = Tr("Unsupported DDS format: ", "Desteklenmeyen DDS formatı: ") + ToUtf8(path);
	return false;
}

Image DxtRoundTrip(const Image& img, DxtFormat fmt)
{
	Image out;
	out.Resize(img.w, img.h);
	std::vector<uint8_t> data = Compress(img, fmt);
	Decompress(data.data(), out, fmt);
	return out;
}
