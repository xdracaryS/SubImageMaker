#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>

// Proje dosyası için küçük bir JSON okuyucu/yazıcı.
struct JsonValue
{
	enum class Type { Null, Bool, Number, String, Array, Object };
	Type type = Type::Null;
	bool b = false;
	double num = 0;
	std::string str;
	std::vector<JsonValue> arr;
	std::vector<std::pair<std::string, JsonValue>> obj;

	const JsonValue* Get(const std::string& key) const;
	double Num(const std::string& key, double def) const;
	std::string Str(const std::string& key, const std::string& def) const;
	bool Bool(const std::string& key, bool def) const;
};

bool JsonParse(const std::string& text, JsonValue& out, std::string& err);
std::string JsonEscape(const std::string& s);
