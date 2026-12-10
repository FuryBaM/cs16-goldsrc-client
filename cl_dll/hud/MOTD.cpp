/***
*
*	Copyright (c) 1999, Valve LLC. All rights reserved.
*	
*	This product contains software technology licensed from Id 
*	Software, Inc. ("Id Technology").  Id Technology (c) 1996 Id Software, Inc. 
*	All Rights Reserved.
*
*   Use, distribution, and modification of this source code and/or resulting
*   object code is restricted to non-commercial enhancements to products from
*   Valve LLC.  All other use, distribution, or modification is prohibited
*   without written permission from Valve LLC.
*
****/
//
// MOTD.cpp
//
// for displaying a server-sent message of the day
//

#include "hud.h"
#include "cl_util.h"
#include "parsemsg.h"
#include "kbutton.h"
#include "triangleapi.h"
#include <ctype.h>
#include <string.h>
#include <stdio.h>
#include "draw_util.h"

namespace
{
bool StartsWithInsensitive(const char* text, const char* prefix)
{
	while (*prefix)
	{
		if (!*text || tolower((unsigned char)*text) != tolower((unsigned char)*prefix))
			return false;
		++text;
		++prefix;
	}
	return true;
}

bool ContainsInsensitive(const char* text, const char* needle)
{
	if (!text || !needle || !*needle)
		return false;
	for (const char* p = text; *p; ++p)
	{
		if (StartsWithInsensitive(p, needle))
			return true;
	}
	return false;
}

bool LooksLikeHtmlMotd(const char* text)
{
	if (!text)
		return false;

	const unsigned char* bytes = (const unsigned char*)text;
	if (bytes[0] == 0xef && bytes[1] == 0xbb && bytes[2] == 0xbf)
		text += 3;

	while (*text && isspace((unsigned char)*text))
		++text;

	static const char* leadingPrefixes[] =
	{
		"<!doctype", "<html", "<head", "<body", "<meta", "<style", "<script",
		"<div", "<p>", "<p ", "<center", "<font", "<table",
		"<h1", "<h2", "<h3", "<h4", "<h5", "<h6",
		"<br", "<img", "<a ", "<pre"
	};
	for (int i = 0; i < ARRAYSIZE(leadingPrefixes); ++i)
	{
		if (StartsWithInsensitive(text, leadingPrefixes[i]))
			return true;
	}

	static const char* anywhereTags[] =
	{
		"</html>", "</body>", "</head>", "</style>", "</script>",
		"</div>", "</p>", "</font>", "</center>", "</table>",
		"<br>", "<br/>", "<br />"
	};
	for (int i = 0; i < ARRAYSIZE(anywhereTags); ++i)
	{
		if (ContainsInsensitive(text, anywhereTags[i]))
			return true;
	}

	return false;
}

bool TagNameIs(const char* tagName, size_t nameLen, const char* expected)
{
	if (strlen(expected) != nameLen)
		return false;
	for (size_t i = 0; i < nameLen; ++i)
	{
		if (tolower((unsigned char)tagName[i]) != tolower((unsigned char)expected[i]))
			return false;
	}
	return true;
}

const char* SkipHtmlComment(const char* p)
{
	p += 4; // skip "<!--"
	while (*p)
	{
		if (p[0] == '-' && p[1] == '-' && p[2] == '>')
			return p + 3;
		++p;
	}
	return p;
}

const char* SkipIgnoredElement(const char* p, const char* closeTag)
{
	// Advance past opening tag '>'
	char quote = 0;
	while (*p)
	{
		if (quote)
		{
			if (*p == quote)
				quote = 0;
		}
		else if (*p == '"' || *p == '\'')
		{
			quote = *p;
		}
		else if (*p == '>')
		{
			++p;
			break;
		}
		++p;
	}

	// Skip body until matching closing tag (or end of truncated stream)
	const size_t closeLen = strlen(closeTag);
	while (*p)
	{
		if (StartsWithInsensitive(p, closeTag))
		{
			const char after = p[closeLen];
			if (after == '>' || isspace((unsigned char)after))
			{
				p += closeLen;
				while (*p && *p != '>')
					++p;
				if (*p == '>')
					++p;
				return p;
			}
		}
		++p;
	}
	return p;
}

bool DecodeHtmlEntity(const char*& p, char* out, size_t& outLen, size_t outCap)
{
	if (*p != '&')
		return false;

	const char* semi = nullptr;
	for (int i = 1; i <= 12 && p[i]; ++i)
	{
		if (p[i] == ';')
		{
			semi = p + i;
			break;
		}
		if (isspace((unsigned char)p[i]) || p[i] == '<' || p[i] == '&')
			break;
	}
	if (!semi)
		return false;

	const size_t entityLen = static_cast<size_t>(semi - (p + 1));
	const char* body = p + 1;
	auto match = [&](const char* name) {
		return entityLen == strlen(name) && StartsWithInsensitive(body, name);
	};

	const char* emitStr = nullptr;
	char single[2] = { 0, 0 };
	if (match("nbsp")) single[0] = ' ';
	else if (match("amp")) single[0] = '&';
	else if (match("lt")) single[0] = '<';
	else if (match("gt")) single[0] = '>';
	else if (match("quot")) single[0] = '"';
	else if (match("apos")) single[0] = '\'';
	else if (match("mdash") || match("ndash")) single[0] = '-';
	else if (match("bull")) single[0] = '*';
	else if (match("copy")) emitStr = "(c)";
	else if (entityLen >= 2 && body[0] == '#')
	{
		unsigned int code = 0;
		bool valid = false;
		if (entityLen >= 3 && (body[1] == 'x' || body[1] == 'X'))
		{
			valid = true;
			for (size_t i = 2; i < entityLen; ++i)
			{
				const char ch = body[i];
				code <<= 4;
				if (ch >= '0' && ch <= '9') code += ch - '0';
				else if (ch >= 'a' && ch <= 'f') code += 10 + ch - 'a';
				else if (ch >= 'A' && ch <= 'F') code += 10 + ch - 'A';
				else { valid = false; break; }
			}
		}
		else
		{
			valid = true;
			for (size_t i = 1; i < entityLen; ++i)
			{
				if (body[i] < '0' || body[i] > '9') { valid = false; break; }
				code = code * 10 + (body[i] - '0');
			}
		}

		if (valid)
		{
			if (code == 160 || code == 9) single[0] = ' ';
			else if (code == 10) single[0] = '\n';
			else if (code == 169) emitStr = "(c)";
			else if (code >= 32 && code <= 126) single[0] = static_cast<char>(code);
			else { p = semi + 1; return true; } // consume unsupported Unicode entity cleanly
		}
		else
		{
			return false;
		}
	}
	else
	{
		return false;
	}

	if (!emitStr)
		emitStr = single;
	while (*emitStr && outLen + 1 < outCap)
		out[outLen++] = *emitStr++;
	p = semi + 1;
	return true;
}

void AppendNormalizedAndWrapped(const char* src, char* out, size_t outSize)
{
	if (!out || outSize == 0)
		return;

	char normalized[MAX_MOTD_LENGTH]{};
	size_t nLen = 0;
	bool pendingSpace = false;
	int consecutiveNewlines = 0;
	bool seenContent = false;

	for (const char* p = src; *p && nLen + 2 < sizeof(normalized); ++p)
	{
		const unsigned char c = static_cast<unsigned char>(*p);
		if (c == '\r')
			continue;
		if (c == '\n')
		{
			pendingSpace = false;
			if (!seenContent)
				continue;
			if (consecutiveNewlines < 2)
			{
				normalized[nLen++] = '\n';
				++consecutiveNewlines;
			}
			continue;
		}
		if (c == ' ' || c == '\t')
		{
			if (seenContent && consecutiveNewlines == 0)
				pendingSpace = true;
			continue;
		}
		if (pendingSpace && nLen + 2 < sizeof(normalized))
		{
			normalized[nLen++] = ' ';
			pendingSpace = false;
		}
		normalized[nLen++] = static_cast<char>(c);
		seenContent = true;
		consecutiveNewlines = 0;
	}

	while (nLen > 0 && (normalized[nLen - 1] == '\n' || normalized[nLen - 1] == ' '))
		--nLen;
	normalized[nLen] = '\0';

	// Word-wrap long lines at 76 codepoints without splitting multi-byte UTF-8 glyphs.
	constexpr int maxCols = 76;
	size_t outLen = 0;
	const char* lineStart = normalized;
	while (*lineStart && outLen + 1 < outSize)
	{
		const char* lineEnd = lineStart;
		int cols = 0;
		const char* lastBreak = nullptr;
		const char* wrapPoint = nullptr;
		while (*lineEnd && *lineEnd != '\n')
		{
			const unsigned char b = static_cast<unsigned char>(*lineEnd);
			if (b == ' ')
				lastBreak = lineEnd;
			if ((b & 0xC0) != 0x80)
			{
				if (cols >= maxCols)
				{
					wrapPoint = lineEnd;
					break;
				}
				++cols;
			}
			++lineEnd;
		}

		if (wrapPoint)
		{
			const char* cut = lastBreak ? lastBreak : wrapPoint;
			for (const char* cp = lineStart; cp < cut && outLen + 1 < outSize; ++cp)
				out[outLen++] = *cp;
			while (outLen > 0 && out[outLen - 1] == ' ')
				--outLen;
			if (outLen + 1 < outSize)
				out[outLen++] = '\n';
			lineStart = lastBreak ? (lastBreak + 1) : wrapPoint;
			while (*lineStart == ' ')
				++lineStart;
		}
		else
		{
			for (const char* cp = lineStart; cp < lineEnd && outLen + 1 < outSize; ++cp)
				out[outLen++] = *cp;
			if (*lineEnd == '\n')
			{
				if (outLen + 1 < outSize)
					out[outLen++] = '\n';
				lineStart = lineEnd + 1;
			}
			else
			{
				lineStart = lineEnd;
			}
		}
	}
	out[outLen] = '\0';
}
}

bool CS16_FormatMotdText(const char* raw, char* out, size_t outSize)
{
	if (!out || outSize == 0)
		return false;
	out[0] = '\0';
	if (!raw || !*raw)
		return false;

	const unsigned char* bytes = reinterpret_cast<const unsigned char*>(raw);
	if (bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF)
		raw += 3;

	char scratch[MAX_MOTD_LENGTH * 2]{};
	size_t sLen = 0;

	if (!LooksLikeHtmlMotd(raw))
	{
		for (const char* p = raw; *p && sLen + 1 < sizeof(scratch); ++p)
		{
			if (*p != '\r')
				scratch[sLen++] = *p;
		}
		scratch[sLen] = '\0';
	}
	else
	{
		const char* p = raw;
		while (*p && sLen + 4 < sizeof(scratch))
		{
			if (StartsWithInsensitive(p, "<!--"))
			{
				p = SkipHtmlComment(p);
				continue;
			}
			if (*p == '<')
			{
				const char* afterLt = p + 1;
				bool isClose = false;
				if (*afterLt == '/')
				{
					isClose = true;
					++afterLt;
				}
				while (*afterLt && isspace((unsigned char)*afterLt))
					++afterLt;
				const char* nameStart = afterLt;
				while (*afterLt && (isalnum((unsigned char)*afterLt) || *afterLt == '!' || *afterLt == '-'))
					++afterLt;
				const size_t nameLen = static_cast<size_t>(afterLt - nameStart);

				if (!isClose && TagNameIs(nameStart, nameLen, "style"))
				{
					p = SkipIgnoredElement(p, "</style");
					continue;
				}
				if (!isClose && TagNameIs(nameStart, nameLen, "script"))
				{
					p = SkipIgnoredElement(p, "</script");
					continue;
				}
				if (!isClose && TagNameIs(nameStart, nameLen, "title"))
				{
					p = SkipIgnoredElement(p, "</title");
					continue;
				}
				if (!isClose && TagNameIs(nameStart, nameLen, "noscript"))
				{
					p = SkipIgnoredElement(p, "</noscript");
					continue;
				}

				// Locate closing '>' respecting attribute quotes.
				char quote = 0;
				const char* gt = afterLt;
				while (*gt)
				{
					if (quote)
					{
						if (*gt == quote)
							quote = 0;
					}
					else if (*gt == '"' || *gt == '\'')
					{
						quote = *gt;
					}
					else if (*gt == '>')
					{
						break;
					}
					++gt;
				}
				if (*gt != '>')
					break; // truncated unclosed tag at end of stream

				if (TagNameIs(nameStart, nameLen, "br") ||
					TagNameIs(nameStart, nameLen, "hr") ||
					TagNameIs(nameStart, nameLen, "p") ||
					TagNameIs(nameStart, nameLen, "div") ||
					TagNameIs(nameStart, nameLen, "tr") ||
					TagNameIs(nameStart, nameLen, "blockquote") ||
					TagNameIs(nameStart, nameLen, "pre") ||
					TagNameIs(nameStart, nameLen, "center") ||
					TagNameIs(nameStart, nameLen, "ul") ||
					TagNameIs(nameStart, nameLen, "ol") ||
					TagNameIs(nameStart, nameLen, "h1") ||
					TagNameIs(nameStart, nameLen, "h2") ||
					TagNameIs(nameStart, nameLen, "h3") ||
					TagNameIs(nameStart, nameLen, "h4") ||
					TagNameIs(nameStart, nameLen, "h5") ||
					TagNameIs(nameStart, nameLen, "h6"))
				{
					scratch[sLen++] = '\n';
				}
				else if (TagNameIs(nameStart, nameLen, "li"))
				{
					scratch[sLen++] = '\n';
					if (!isClose)
					{
						scratch[sLen++] = '*';
						scratch[sLen++] = ' ';
					}
				}
				else if (!isClose && (TagNameIs(nameStart, nameLen, "td") || TagNameIs(nameStart, nameLen, "th")))
				{
					if (sLen > 0 && scratch[sLen - 1] != '\n' && scratch[sLen - 1] != ' ')
					{
						scratch[sLen++] = ' ';
						scratch[sLen++] = ' ';
					}
				}

				p = gt + 1;
				continue;
			}
			if (*p == '&' && DecodeHtmlEntity(p, scratch, sLen, sizeof(scratch)))
				continue;
			if (*p == '\n' || *p == '\r')
			{
				if (sLen > 0 && scratch[sLen - 1] != '\n' && scratch[sLen - 1] != ' ')
					scratch[sLen++] = ' ';
				++p;
				continue;
			}
			scratch[sLen++] = *p++;
		}
		scratch[sLen] = '\0';
	}

	AppendNormalizedAndWrapped(scratch, out, outSize);
	for (const char* p = out; *p; ++p)
	{
		if (!isspace(static_cast<unsigned char>(*p)))
			return true;
	}
	out[0] = '\0';
	return false;
}

DECLARE_MESSAGE(m_MOTD, MOTD)

int CHudMOTD :: Init( void )
{
	gHUD.AddHudElem( this );

	HOOK_MESSAGE( MOTD );

	cl_hide_motd = CVAR_CREATE("cl_hide_motd", "0", FCVAR_ARCHIVE); // hide motd
	Reset();

	return 1;
}

int CHudMOTD :: VidInit( void )
{
	// Load sprites here
	return 1;
}

void CHudMOTD :: Reset( void )
{
	m_iFlags &= ~HUD_DRAW;  // start out inactive
	m_szMOTD[0] = 0;
	m_iLines = 0;
	m_bShow = false;
	ignoreThisMotd = false;
}

#define LINE_HEIGHT  13
#define ROW_GAP  13
#define ROW_RANGE_MIN 30
#define ROW_RANGE_MAX ( ScreenHeight - 100 )
int CHudMOTD :: Draw( float fTime )
{
	gHUD.m_iNoConsolePrint &= ~( 1 << 1 );
	if( !m_bShow )
		return 1;

	if( cl_hide_motd->value )
	{
		Reset();
		return 1;
	}

	gHUD.m_iNoConsolePrint |= 1 << 1;
	// find the top of where the MOTD should be drawn,  so the whole thing is centered in the screen
	const int lineHeight = max(LINE_HEIGHT, DrawUtils::HudTextTall() + 2);
	int maxLineWidth = 0;
	for (char* scan = m_szMOTD; *scan; )
	{
		char* lineEnd = scan;
		while (*lineEnd && *lineEnd != '\n')
			++lineEnd;
		const char saved = *lineEnd;
		*lineEnd = '\0';
		const int w = DrawUtils::HudStringLen(scan);
		if (w > maxLineWidth)
			maxLineWidth = w;
		*lineEnd = saved;
		scan = saved ? (lineEnd + 1) : lineEnd;
	}

	const int boxWidth = min(ScreenWidth - 60, max(120, maxLineWidth));
	int ypos = (ScreenHeight - lineHeight * m_iLines) / 2; // shift it up slightly
	char *ch = m_szMOTD;
	int xpos = max(30, (ScreenWidth - boxWidth) / 2);
	int xmax = xpos + boxWidth;
	int height = lineHeight * m_iLines;
	int ypos_r = ypos;
	if( height > ROW_RANGE_MAX )
	{
		ypos = ROW_RANGE_MIN + 7 + scroll;
		if( ypos  > ROW_RANGE_MIN + 4 )
			scroll-= (ypos - ( ROW_RANGE_MIN + 4))/3.0;
		if( ypos + height < ROW_RANGE_MAX )
			scroll+= (ROW_RANGE_MAX - (ypos + height))/ 3.0;
		ypos_r = ROW_RANGE_MIN;
		height = ROW_RANGE_MAX;
	}
	if( xmax > ScreenWidth - 30 ) xmax = ScreenWidth - 30;
	char *next_line;
	DrawUtils::DrawRectangle(xpos-5, ypos_r - 5, xmax - xpos+10, height + 10);
	while ( *ch )
	{
		for ( next_line = ch; *next_line != '\n' && *next_line != 0; next_line++ )
			;
		char *top = next_line;
		if ( *top == '\n' )
			*top = 0;
		else
			top = NULL;

		// find where to start drawing the line
		if( (ypos > ROW_RANGE_MIN) && (ypos + lineHeight <= ypos_r + height) )
			DrawUtils::DrawHudString( xpos, ypos, xmax, ch, 255, 180, 0 );

		ypos += lineHeight;

		if ( top )  // restore 
			*top = '\n';
		ch = next_line;
		if ( *ch == '\n' )
			ch++;

		if ( ypos > (ScreenHeight - 20) )
			break;  // don't let it draw too low
	}
	
	return 1;
}

int CHudMOTD :: MsgFunc_MOTD( const char *pszName, int iSize, void *pbuf )
{
	if( cl_hide_motd->value )
		return 1;

	if ( m_iFlags & HUD_DRAW )
	{
		Reset(); // clear the current MOTD in prep for this one
	}

	BufferReader reader( pszName, pbuf, iSize );

	int is_finished = reader.ReadByte();
	const char* chunk = reader.ReadString();
	if (reader.Bad())
		return 0;

	if (ignoreThisMotd)
	{
		if (is_finished)
			Reset();
		return 1;
	}

	const size_t used = strlen(m_szMOTD);
	if (used < sizeof(m_szMOTD) - 1)
		strncat(m_szMOTD, chunk, sizeof(m_szMOTD) - used - 1);

	if ( is_finished )
	{
		char formatted[MAX_MOTD_LENGTH]{};
		if ( !CS16_FormatMotdText( m_szMOTD, formatted, sizeof(formatted) ) )
		{
			Reset();
			return 1;
		}
		strncpy( m_szMOTD, formatted, sizeof(m_szMOTD) - 1 );
		m_szMOTD[sizeof(m_szMOTD) - 1] = '\0';

		int length = 0;
		m_iLines = 0;
		m_iMaxLength = 0;
		m_iFlags |= HUD_DRAW;

		for ( char *sz = m_szMOTD; *sz != 0; sz++ )  // count the number of lines in the MOTD
		{
			if ( *sz == '\n' )
			{
				m_iLines++;
				if( length > m_iMaxLength )
					m_iMaxLength = length;
				length = 0;
			}
			else
			{
				length++;
			}
		}

		m_iLines++;
		if( length > m_iMaxLength )
			m_iMaxLength = length;
		m_bShow = true;
	}

	return 1;
}
