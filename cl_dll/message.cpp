/***
*
*	Copyright (c) 1996-2002, Valve LLC. All rights reserved.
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
// Message.cpp
//
// implementation of CHudMessage class
//
#include "hud.h"
#include "cl_util.h"
#include <string.h>
#include <stdio.h>
#include "parsemsg.h"
#include "draw_util.h"
#include "cs_localize.h"

DECLARE_MESSAGE(m_Message, HudText);
DECLARE_MESSAGE(m_Message, GameTitle);
DECLARE_MESSAGE(m_Message, HudTextPro);
DECLARE_MESSAGE(m_Message, HudTextArgs);

int CHudMessage::Init(void)
{
	HOOK_MESSAGE(HudText);
	HOOK_MESSAGE(GameTitle);
	HOOK_MESSAGE(HudTextPro);
	HOOK_MESSAGE(HudTextArgs);

	gHUD.AddHudElem(this);
	Reset();

	return 1;
}

int CHudMessage::VidInit(void)
{
	m_HUD_title_half = gHUD.GetSpriteIndex("title_half");
	m_HUD_title_life = gHUD.GetSpriteIndex("title_life");

	return 1;
}


void CHudMessage::Reset(void)
{
	for (auto& entry : m_messages)
		entry.text.clear();

	m_gameTitleTime = 0;
	m_pGameTitle = NULL;
}


float CHudMessage::FadeBlend(float fadein, float fadeout, float hold, float localTime)
{
	float fadeTime = fadein + hold;
	float fadeBlend;

	if (localTime < 0)
		return 0;

	if (localTime < fadein)
	{
		fadeBlend = 1 - ((fadein - localTime) / fadein);
	}
	else if (localTime > fadeTime)
	{
		if (fadeout > 0)
			fadeBlend = 1 - ((localTime - fadeTime) / fadeout);
		else
			fadeBlend = 0;
	}
	else
		fadeBlend = 1;

	return fadeBlend;
}


int	CHudMessage::XPosition(float x, int width, int totalWidth)
{
	int xPos;

	if (x == -1)
	{
		xPos = (ScreenWidth - width) / 2;
	}
	else
	{
		if (x < 0)
			xPos = (1.0 + x) * ScreenWidth - totalWidth;	// Alight right
		else
			xPos = x * ScreenWidth;
	}

	if (xPos + width > ScreenWidth)
		xPos = ScreenWidth - width;
	if (xPos < 0)
		xPos = 0;

	return xPos;
}


int CHudMessage::YPosition(float y, int height)
{
	int yPos;

	if (y == -1)	// Centered?
		yPos = (ScreenHeight - height) * 0.5;
	else
	{
		// Alight bottom?
		if (y < 0)
			yPos = (1.0 + y) * ScreenHeight - height;	// Alight bottom
		else // align top
			yPos = y * ScreenHeight;
	}

	if (yPos + height > ScreenHeight)
		yPos = ScreenHeight - height;
	else if (yPos < 0)
		yPos = 0;

	return yPos;
}


void CHudMessage::MessageScanNextChar(void)
{
	int srcRed = m_parms.pMessage->r1;
	int srcGreen = m_parms.pMessage->g1;
	int srcBlue = m_parms.pMessage->b1;
	int destRed, destGreen, destBlue, blend;
	destRed = destGreen = destBlue = blend = 0;

	switch (m_parms.pMessage->effect)
	{
		// Fade-in / Fade-out
	case 0:
	case 1:
		destRed = destGreen = destBlue = 0;
		blend = m_parms.fadeBlend;
		break;

	case 2:
		m_parms.charTime += m_parms.pMessage->fadein;
		if (m_parms.charTime > m_parms.time)
		{
			srcRed = srcGreen = srcBlue = 0;
			blend = 0;	// pure source
		}
		else
		{
			float deltaTime = m_parms.time - m_parms.charTime;

			destRed = destGreen = destBlue = 0;
			if (m_parms.time > m_parms.fadeTime)
			{
				blend = m_parms.fadeBlend;
			}
			else if (deltaTime > m_parms.pMessage->fxtime)
				blend = 0;	// pure dest
			else
			{
				destRed = m_parms.pMessage->r2;
				destGreen = m_parms.pMessage->g2;
				destBlue = m_parms.pMessage->b2;
				blend = 255 - (deltaTime * (1.0 / m_parms.pMessage->fxtime) * 255.0 + 0.5);
			}
		}
		break;
	}
	if (blend > 255)
		blend = 255;
	else if (blend < 0)
		blend = 0;

	m_parms.r = ((srcRed * (255 - blend)) + (destRed * blend)) >> 8;
	m_parms.g = ((srcGreen * (255 - blend)) + (destGreen * blend)) >> 8;
	m_parms.b = ((srcBlue * (255 - blend)) + (destBlue * blend)) >> 8;
	m_parms.a = 255;

	// The stock GoldSrc font is additive, so fading RGB toward black makes it
	// disappear. Normal VGUI blending would instead leave an opaque black
	// glyph. Preserve the source hue and express black fades as real alpha.
	if (m_parms.pMessage->effect == 0 || m_parms.pMessage->effect == 1)
	{
		m_parms.r = srcRed;
		m_parms.g = srcGreen;
		m_parms.b = srcBlue;
		m_parms.a = 255 - blend;
	}
	else if (m_parms.pMessage->effect == 2)
	{
		if (m_parms.charTime > m_parms.time)
			m_parms.a = 0;
		else if (m_parms.time > m_parms.fadeTime)
		{
			m_parms.r = srcRed;
			m_parms.g = srcGreen;
			m_parms.b = srcBlue;
			m_parms.a = 255 - blend;
		}
	}

	if (m_parms.pMessage->effect == 1 && m_parms.charTime != 0)
	{
		const bool unicodeMessage =
			CS16_HudTextNeedsUnicode(m_parms.pMessage->pMessage);
		if (m_parms.x >= 0 && m_parms.y >= 0 &&
			(m_parms.x + DrawUtils::HudCharacterWidth(m_parms.text,
				unicodeMessage)) <= ScreenWidth)
			DrawUtils::TextMessageDrawChar(m_parms.x, m_parms.y, m_parms.text,
				m_parms.pMessage->r2, m_parms.pMessage->g2,
				m_parms.pMessage->b2, 0.0f, unicodeMessage, 255);
	}
}


void CHudMessage::MessageScanStart(void)
{
	switch (m_parms.pMessage->effect)
	{
		// Fade-in / out with flicker
	case 1:
	case 0:
		m_parms.fadeTime = m_parms.pMessage->fadein + m_parms.pMessage->holdtime;


		if (m_parms.time < m_parms.pMessage->fadein)
		{
			m_parms.fadeBlend = ((m_parms.pMessage->fadein - m_parms.time) * (1.0 / m_parms.pMessage->fadein) * 255);
		}
		else if (m_parms.time > m_parms.fadeTime)
		{
			if (m_parms.pMessage->fadeout > 0)
				m_parms.fadeBlend = (((m_parms.time - m_parms.fadeTime) / m_parms.pMessage->fadeout) * 255);
			else
				m_parms.fadeBlend = 255; // Pure dest (off)
		}
		else
			m_parms.fadeBlend = 0;	// Pure source (on)
		m_parms.charTime = 0;

		if (m_parms.pMessage->effect == 1 && (rand() % 100) < 10)
			m_parms.charTime = 1;
		break;

	case 2:
		m_parms.fadeTime = (m_parms.pMessage->fadein * m_parms.length) + m_parms.pMessage->holdtime;

		if (m_parms.time > m_parms.fadeTime && m_parms.pMessage->fadeout > 0)
			m_parms.fadeBlend = (((m_parms.time - m_parms.fadeTime) / m_parms.pMessage->fadeout) * 255);
		else
			m_parms.fadeBlend = 0;
		break;
	}
}


void CHudMessage::MessageDrawScan(client_textmessage_t* pMessage, float time)
{
	char legacyText[4096];
	const char* text = CS16_LegacyHudText(pMessage->pMessage, legacyText, sizeof(legacyText));
	const bool unicodeMessage = CS16_HudTextNeedsUnicode(legacyText);
	m_parms.lines = 1;
	m_parms.time = time;
	m_parms.pMessage = pMessage;
	m_parms.length = 0;
	m_parms.totalWidth = 0;
	int width = 0;
	for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p; ++p)
	{
		if (*p == '\n')
		{
			m_parms.lines++;
			if (width > m_parms.totalWidth)
				m_parms.totalWidth = width;
			width = 0;
		}
		else
		{
			width += DrawUtils::HudCharacterWidth(*p, unicodeMessage);
		}
		++m_parms.length;
	}
	if (width > m_parms.totalWidth)
		m_parms.totalWidth = width;
	m_parms.totalHeight = (m_parms.lines * gHUD.GetCharHeight());
	m_parms.y = YPosition(pMessage->y, m_parms.totalHeight);
	m_parms.charTime = 0;

	MessageScanStart();

	const unsigned char* line = reinterpret_cast<const unsigned char*>(text);
	while (*line)
	{
		m_parms.width = 0;
		const unsigned char* end = line;
		for (; *end && *end != '\n'; ++end)
			m_parms.width += DrawUtils::HudCharacterWidth(*end, unicodeMessage);

		m_parms.x = XPosition(pMessage->x, m_parms.width, m_parms.totalWidth);

		for (; line != end; ++line)
		{
			m_parms.text = *line;
			int next = m_parms.x +
				DrawUtils::HudCharacterWidth(m_parms.text, unicodeMessage);
			MessageScanNextChar();

			if (m_parms.x >= 0 && m_parms.y >= 0 && next <= ScreenWidth)
				m_parms.x += DrawUtils::TextMessageDrawChar(m_parms.x,
					m_parms.y, m_parms.text, m_parms.r, m_parms.g,
					m_parms.b, 0.0f, unicodeMessage, m_parms.a);
		}

		m_parms.y += gHUD.GetCharHeight();
		if (*line == '\n')
			++line;
	}
}


int CHudMessage::Draw(float fTime)
{
	int drawn;
	drawn = 0;

	if (m_gameTitleTime > 0)
	{
		float localTime = gHUD.m_flTime - m_gameTitleTime;
		float brightness;

		// Maybe timer isn't set yet
		if (m_gameTitleTime > gHUD.m_flTime)
			m_gameTitleTime = gHUD.m_flTime;

		if (localTime > (m_pGameTitle->fadein + m_pGameTitle->holdtime + m_pGameTitle->fadeout))
			m_gameTitleTime = 0;
		else
		{
			brightness = FadeBlend(m_pGameTitle->fadein, m_pGameTitle->fadeout, m_pGameTitle->holdtime, localTime);

			int halfWidth = gHUD.GetSpriteRect(m_HUD_title_half).Width();
			int fullWidth = halfWidth + gHUD.GetSpriteRect(m_HUD_title_life).Width();
			int fullHeight = gHUD.GetSpriteRect(m_HUD_title_half).Height();

			int x = XPosition(m_pGameTitle->x, fullWidth, fullWidth);
			int y = YPosition(m_pGameTitle->y, fullHeight);


			SPR_Set(gHUD.GetSprite(m_HUD_title_half), brightness * m_pGameTitle->r1, brightness * m_pGameTitle->g1, brightness * m_pGameTitle->b1);
			SPR_DrawAdditive(0, x, y, &gHUD.GetSpriteRect(m_HUD_title_half));

			SPR_Set(gHUD.GetSprite(m_HUD_title_life), brightness * m_pGameTitle->r1, brightness * m_pGameTitle->g1, brightness * m_pGameTitle->b1);
			SPR_DrawAdditive(0, x + halfWidth, y, &gHUD.GetSpriteRect(m_HUD_title_life));

			drawn = 1;
		}
	}
	// MessageDrawScan uses m_parms.time for the current message's local time.
	const float previousTime = m_parms.time;
	for (auto& entry : m_messages)
	{
		if (!entry.text.empty())
		{
			if (entry.startTime > gHUD.m_flTime)
				entry.startTime = gHUD.m_flTime + previousTime - entry.startTime + 0.2f;
			client_textmessage_t* pMessage = &entry.message;

			// Effect 2 uses the fade-in duration for each character.
			const float fadeIn = pMessage->fadein * (pMessage->effect == 2 ? entry.text.size() : 1);
			const float endTime = entry.startTime + fadeIn + pMessage->fadeout + pMessage->holdtime;

			if (fTime <= endTime)
			{
				float messageTime = fTime - entry.startTime;

				// Draw the message
				// effect 0 is fade in/fade out
				// effect 1 is flickery credits
				// effect 2 is write out (training room)
				MessageDrawScan(pMessage, messageTime);

				drawn++;
			}
			else
			{
				entry.text.clear();
			}
		}
	}

	// Remember the time -- to fix up level transitions
	m_parms.time = gHUD.m_flTime;
	// Don't call until we get another message
	if (!drawn)
		m_iFlags &= ~HUD_DRAW;

	return 1;
}


namespace
{
client_textmessage_t ResolveHudText(const char* name)
{
	client_textmessage_t message{};
	const char* key = name[0] == '#' ? name + 1 : name;
	if (const client_textmessage_t* title = TextMessageGet(key))
		message = *title;
	else
	{
		message.effect = 2;
		message.r1 = message.g1 = message.b1 = message.a1 = 100;
		message.r2 = 240;
		message.g2 = 110;
		message.x = -1;
		message.y = 0.7f;
		message.fadein = 0.01f;
		message.fadeout = 1.5f;
		message.fxtime = 0.25f;
		message.holdtime = 5.0f;
	}
	if (!message.pMessage)
		message.pMessage = name;
	if (message.pMessage[0] == '#')
		message.pMessage = CS16_Localize(message.pMessage);

	return message;
}
}

void CHudMessage::QueueMessage(const client_textmessage_t& message, float time, bool replaceAtPosition)
{
	if (!message.pMessage || !message.pMessage[0])
		return;

	QueuedMessage* slot = nullptr;
	for (auto& entry : m_messages)
	{
		if (entry.text.empty())
		{
			if (!slot)
				slot = &entry;
		}
		else if (replaceAtPosition && entry.text == message.pMessage)
			return;
	}
	if (!slot)
		return;

	if (replaceAtPosition)
	{
		for (auto& entry : m_messages)
		{
			if (!entry.text.empty() && fabs(message.x - entry.message.x) < 0.0001f &&
				fabs(message.y - entry.message.y) < 0.0001f)
				entry.text.clear();
		}
	}

	slot->text = message.pMessage;
	slot->message = message;
	slot->message.pMessage = slot->text.c_str();
	if (message.effect < 0 || message.effect > 2)
	{
		// Unknown effects show static text for three seconds. Normalize the
		// queued copy so rendering and expiration agree on the same effect.
		slot->message.effect = 0;
		slot->message.fadein = 0.0f;
		slot->message.holdtime = 3.0f;
		slot->message.fadeout = 0.0f;
		slot->message.fxtime = 0.0f;
	}
	slot->startTime = time;
	m_parms.time = time;
	m_iFlags |= HUD_DRAW;
}

void CHudMessage::MessageAdd(const char* pName, float time)
{
	client_textmessage_t message = ResolveHudText(pName);

	// Plain HUD messages have no arguments.
	char stripped[512];
	if (CS16_HasFormatPlaceholder(message.pMessage))
	{
		strncpy(stripped, message.pMessage, sizeof(stripped) - 1);
		stripped[sizeof(stripped) - 1] = 0;
		CS16_StripFormatPlaceholders(stripped);
		message.pMessage = stripped;
	}

	QueueMessage(message, time, true);
}

int CHudMessage::MsgFunc_HudText(const char* pszName, int iSize, void* pbuf)
{
	BufferReader reader(pszName, pbuf, iSize);

	const char* pString = reader.ReadString();
	if (reader.Bad())
		return 0;

	MessageAdd(pString, gHUD.m_flTime);
	return 1;
}


int CHudMessage::MsgFunc_GameTitle(const char* pszName, int iSize, void* pbuf)
{
	m_pGameTitle = TextMessageGet("GAMETITLE");
	if (m_pGameTitle != NULL)
	{
		m_gameTitleTime = gHUD.m_flTime;

		// Turn on drawing
		m_iFlags |= HUD_DRAW;
	}

	return 1;
}

void CHudMessage::MessageAdd(client_textmessage_t* newMessage)
{
	QueueMessage(*newMessage, gHUD.m_flTime, false);
}

int CHudMessage::MsgFunc_HudTextPro(const char* pszName, int iSize, void* pbuf)
{
	// Steam handles HudText and HudTextPro alike. The server decides which
	// optional hints to send using the player's _ah userinfo.
	return MsgFunc_HudText(pszName, iSize, pbuf);
}

int CHudMessage::MsgFunc_HudTextArgs(const char* pszName, int iSize, void* pbuf)
{
	BufferReader reader(pszName, pbuf, iSize);

	char szName[128];
	strncpy(szName, reader.ReadString(), sizeof(szName));
	szName[sizeof(szName) - 1] = 0;

	// The legacy hint byte still precedes the argument count on the wire.
	reader.ReadByte();

	const int argCount = reader.ReadByte();
	const char *rawArgs[4] = { "", "", "", "" };
	for (int i = 0; i < argCount && !reader.Bad(); ++i)
	{
		const char *arg = reader.ReadString();
		if (i < 4)
			rawArgs[i] = arg;
	}
	if (reader.Bad())
		return 0;

	char szArgs[4][128];
	const char* args[4] = { szArgs[0], szArgs[1], szArgs[2], szArgs[3] };
	for (int i = 0; i < 4; i++)
	{
		const char* value = CS16_Localize(rawArgs[i]);
		strncpy(szArgs[i], value, sizeof(szArgs[i]));
		szArgs[i][sizeof(szArgs[i]) - 1] = 0;
	}

	client_textmessage_t message = ResolveHudText(szName);
	char text[512];
	CS16_LocalizeFormat(text, sizeof(text), message.pMessage, args, 4);
	CS16_StripFormatPlaceholders(text);

	message.pMessage = text;
	MessageAdd(&message);
	return 1;
}
