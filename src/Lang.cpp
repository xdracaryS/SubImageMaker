#include "Lang.h"

static Language g_language = Language::English;

Language GetLanguage()
{
	return g_language;
}

void SetLanguage(Language lang)
{
	g_language = lang;
}
