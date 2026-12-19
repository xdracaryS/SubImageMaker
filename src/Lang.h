#pragma once

// Arayüz dili. Varsayılan İngilizce.
enum class Language
{
	English,
	Turkish,
};

Language GetLanguage();
void SetLanguage(Language lang);

// Her metin iki dilde de yazılır: Tr("English", "Türkçe").
inline const char* Tr(const char* en, const char* tr)
{
	return GetLanguage() == Language::Turkish ? tr : en;
}

inline const wchar_t* TrW(const wchar_t* en, const wchar_t* tr)
{
	return GetLanguage() == Language::Turkish ? tr : en;
}
