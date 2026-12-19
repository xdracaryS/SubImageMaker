#include "Lang.h"
#include "Json.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

const JsonValue* JsonValue::Get(const std::string& key) const
{
	if (type != Type::Object)
		return nullptr;
	for (auto& kv : obj)
		if (kv.first == key)
			return &kv.second;
	return nullptr;
}

double JsonValue::Num(const std::string& key, double def) const
{
	auto v = Get(key);
	return v && v->type == Type::Number ? v->num : def;
}

std::string JsonValue::Str(const std::string& key, const std::string& def) const
{
	auto v = Get(key);
	return v && v->type == Type::String ? v->str : def;
}

bool JsonValue::Bool(const std::string& key, bool def) const
{
	auto v = Get(key);
	return v && v->type == Type::Bool ? v->b : def;
}

namespace
{
	struct Parser
	{
		const char* p;
		const char* end;
		std::string err;

		void Ws()
		{
			while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
				++p;
		}

		bool Fail(const char* msg)
		{
			if (err.empty())
				err = msg;
			return false;
		}

		static void AppendUtf8(std::string& s, unsigned cp)
		{
			if (cp < 0x80) s += char(cp);
			else if (cp < 0x800) { s += char(0xC0 | (cp >> 6)); s += char(0x80 | (cp & 0x3F)); }
			else if (cp < 0x10000) { s += char(0xE0 | (cp >> 12)); s += char(0x80 | ((cp >> 6) & 0x3F)); s += char(0x80 | (cp & 0x3F)); }
			else { s += char(0xF0 | (cp >> 18)); s += char(0x80 | ((cp >> 12) & 0x3F)); s += char(0x80 | ((cp >> 6) & 0x3F)); s += char(0x80 | (cp & 0x3F)); }
		}

		bool String(std::string& out)
		{
			if (p >= end || *p != '"')
				return Fail(Tr("'\"' expected", "'\"' bekleniyordu"));
			++p;
			while (p < end && *p != '"')
			{
				if (*p == '\\')
				{
					++p;
					if (p >= end)
						return Fail(Tr("unterminated escape", "bitmemiş kaçış"));
					char c = *p++;
					switch (c)
					{
					case 'n': out += '\n'; break;
					case 't': out += '\t'; break;
					case 'r': out += '\r'; break;
					case 'b': out += '\b'; break;
					case 'f': out += '\f'; break;
					case 'u':
					{
						if (end - p < 4)
							return Fail(Tr("invalid \\u", "geçersiz \\u"));
						char hex[5] = { p[0], p[1], p[2], p[3], 0 };
						p += 4;
						unsigned cp = unsigned(strtoul(hex, nullptr, 16));
						if (cp >= 0xD800 && cp <= 0xDBFF && end - p >= 6 && p[0] == '\\' && p[1] == 'u')
						{
							char hex2[5] = { p[2], p[3], p[4], p[5], 0 };
							unsigned lo = unsigned(strtoul(hex2, nullptr, 16));
							if (lo >= 0xDC00 && lo <= 0xDFFF)
							{
								p += 6;
								cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
							}
						}
						AppendUtf8(out, cp);
						break;
					}
					default: out += c; break;
					}
				}
				else
					out += *p++;
			}
			if (p >= end)
				return Fail(Tr("unterminated string", "bitmemiş metin"));
			++p;
			return true;
		}

		bool Value(JsonValue& v, int depth)
		{
			if (depth > 64)
				return Fail(Tr("nesting too deep", "çok derin"));
			Ws();
			if (p >= end)
				return Fail(Tr("unexpected end", "beklenmeyen son"));
			char c = *p;
			if (c == '{')
			{
				++p;
				v.type = JsonValue::Type::Object;
				Ws();
				if (p < end && *p == '}') { ++p; return true; }
				for (;;)
				{
					Ws();
					std::string key;
					if (!String(key))
						return false;
					Ws();
					if (p >= end || *p != ':')
						return Fail(Tr("':' expected", "':' bekleniyordu"));
					++p;
					JsonValue child;
					if (!Value(child, depth + 1))
						return false;
					v.obj.emplace_back(std::move(key), std::move(child));
					Ws();
					if (p < end && *p == ',') { ++p; continue; }
					if (p < end && *p == '}') { ++p; return true; }
					return Fail(Tr("',' or '}' expected", "',' ya da '}' bekleniyordu"));
				}
			}
			if (c == '[')
			{
				++p;
				v.type = JsonValue::Type::Array;
				Ws();
				if (p < end && *p == ']') { ++p; return true; }
				for (;;)
				{
					JsonValue child;
					if (!Value(child, depth + 1))
						return false;
					v.arr.push_back(std::move(child));
					Ws();
					if (p < end && *p == ',') { ++p; continue; }
					if (p < end && *p == ']') { ++p; return true; }
					return Fail(Tr("',' or ']' expected", "',' ya da ']' bekleniyordu"));
				}
			}
			if (c == '"')
			{
				v.type = JsonValue::Type::String;
				return String(v.str);
			}
			if (end - p >= 4 && !strncmp(p, "true", 4)) { p += 4; v.type = JsonValue::Type::Bool; v.b = true; return true; }
			if (end - p >= 5 && !strncmp(p, "false", 5)) { p += 5; v.type = JsonValue::Type::Bool; v.b = false; return true; }
			if (end - p >= 4 && !strncmp(p, "null", 4)) { p += 4; v.type = JsonValue::Type::Null; return true; }
			if (c == '-' || (c >= '0' && c <= '9'))
			{
				std::string num;
				while (p < end && (strchr("+-.eE", *p) || (*p >= '0' && *p <= '9')))
					num += *p++;
				v.type = JsonValue::Type::Number;
				v.num = strtod(num.c_str(), nullptr);
				return true;
			}
			return Fail(Tr("unexpected character", "beklenmeyen karakter"));
		}
	};
}

bool JsonParse(const std::string& text, JsonValue& out, std::string& err)
{
	Parser ps{ text.data(), text.data() + text.size(), {} };
	if (!ps.Value(out, 0))
	{
		err = Tr("JSON error: ", "JSON hatası: ") + ps.err;
		return false;
	}
	return true;
}

std::string JsonEscape(const std::string& s)
{
	std::string out = "\"";
	for (unsigned char c : s)
	{
		switch (c)
		{
		case '"': out += "\\\""; break;
		case '\\': out += "\\\\"; break;
		case '\n': out += "\\n"; break;
		case '\r': out += "\\r"; break;
		case '\t': out += "\\t"; break;
		default:
			if (c < 0x20)
			{
				char buf[8];
				snprintf(buf, sizeof(buf), "\\u%04x", c);
				out += buf;
			}
			else
				out += char(c);
		}
	}
	out += '"';
	return out;
}
