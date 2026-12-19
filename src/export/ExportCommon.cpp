#define _CRT_SECURE_NO_WARNINGS
#include "ExportInternal.h"

#include <cstring>
#include <string>

namespace ExportUtil {

int Trim(char *s) {
	int i;
	int count = 0;

	/* 空ポインタか? */
	if (s == NULL) { /* yes */
		return -1;
	}

	/* 文字列長を取得する */
	i = (int)strlen(s);

	/* 末尾から順に空白でない位置を探す */
	while (--i >= 0 && s[i] == ' ') count++;

	/* 終端ナル文字を付加する */
	s[i + 1] = '\0';

	/* 先頭から順に空白でない位置を探す */
	i = 0;
	while (s[i] != '\0' && s[i] == ' ') i++;
	strcpy(s, &s[i]);

	return i + count;
}

char *strrstr(const char *string, const char *pattern)
{
	// 文字列終端に達するまで検索を繰り返す。
	const char *last = NULL;
	for (const char *p = string; NULL != (p = strstr(p, pattern)); ++p)
	{
		last = p;
		if ('\0' == *p)
			return (char *)last;
	}
	return (char *)last;
}

char *strcpynosp(char *string1, char *string2)
{
	char *p = string1;
	// 文字列終端に達するまでコピーを繰り返す。
	for (size_t i = 0; i < strlen(string2); i++)
	{
		if (string2[i] != ' ')
		{
			*p++ = string2[i];
		}
	}
	if (*p != '\0') *p = '\0';
	return (char *)string1;
}

std::string EnsureExtension(const std::string &path, const char *ext)
{
	if (path.empty() || ext == NULL || *ext == '\0') return path;
	if (path.find(ext) != std::string::npos) return path;
	return path + ext;
}

std::string StripExtension(const std::string &path, const char *ext)
{
	if (ext != NULL && *ext != '\0') {
		size_t pos = path.find(ext);
		if (pos != std::string::npos) return path.substr(0, pos);
	}
	return path;
}

std::string FileTitle(const std::string &path)
{
	size_t pos = path.find_last_of("\\/");
	return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

std::string DirectoryPart(const std::string &path)
{
	size_t pos = path.find_last_of("\\/");
	return (pos == std::string::npos) ? std::string() : path.substr(0, pos + 1);
}

} // namespace ExportUtil
