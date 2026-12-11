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
// Scoreboard.cpp
//
// implementation of CHudScoreboard class
//

#include "hud.h"
#include "ui/common/cs_localize.h"
#include "cl_util.h"
#include "parsemsg.h"
#include "triangleapi.h"
#include "com_weapons.h"
#include "cdll_dll.h"

#include <string.h>
#include <stdio.h>
#include "draw_util.h"
#include "platform/steam_integration.h"
#include "ui/common/hud_style.h"
#include "ui/vgui1/cs_vgui.h"
#include "ui/vgui2/cs_vgui2.h"

hud_player_info_t   g_PlayerInfoList[MAX_PLAYERS+1]; // player info from the engine
extra_player_info_t	g_PlayerExtraInfo[MAX_PLAYERS+1]; // additional player info sent directly to the client dll
team_info_t         g_TeamInfo[MAX_TEAMS+1];
hostage_info_t      g_HostageInfo[MAX_HOSTAGES+1];
int g_iUser1;
int g_iUser2;
int g_iUser3;
int g_iTeamNumber;


// X positions

int xstart, xend;
int ystart, yend;
// Column edges, laid out right to left from the widest string each column can
// hold. Hard-coded pixel offsets used to work at 640x480, but the HUD font
// scales with the resolution, so at 1080p "DEATHS" grew past its 60 px slot and
// ran into the ping column.
struct ScoreColumn
{
	int start;	// left edge
	int end;	// right edge
};

static ScoreColumn g_colName, g_colAttrib, g_colHp, g_colMoney;
static ScoreColumn g_colKills, g_colDeaths, g_colPing;
static int g_scoreHeadingEnd, g_teamHeadingEnd;

// Widest of a header and the values below it, so neither can spill over.
inline int ColumnWidth( const char *header, const char *widestValue )
{
	return max( DrawUtils::HudStringLen( header ),
		DrawUtils::HudStringLen( widestValue ) );
}

// Places a column to the left of "rightEdge" and returns its left edge, so the
// next column can be chained onto it.
inline int PlaceColumn( ScoreColumn &column, int rightEdge, int width )
{
	column.end = rightEdge;
	column.start = rightEdge - width;
	return column.start;
}

static void ComputeScoreColumns( void )
{
	const int gap = max( 10, DrawUtils::HudStringLen( "  " ) );
	int edge = xend - 15;

	edge = PlaceColumn( g_colPing, edge, ColumnWidth( "PING", "9999" ) ) - gap;
	edge = PlaceColumn( g_colDeaths, edge, ColumnWidth( "DEATHS", "9999" ) ) - gap;
	edge = PlaceColumn( g_colKills, edge, ColumnWidth( "KILLS", "9999" ) ) - gap;
	edge = PlaceColumn( g_colMoney, edge, ColumnWidth( "MONEY", "$999999" ) ) - gap;
	edge = PlaceColumn( g_colHp, edge, ColumnWidth( "HP", "9999" ) ) - gap;
	edge = PlaceColumn( g_colAttrib, edge, ColumnWidth( "Bomb", "Dead" ) ) - gap;

	g_colName.start = xstart + 15;
	g_colName.end = max( g_colName.start, edge );
	// The scoreboard title and team rows can use columns that are empty there.
	g_scoreHeadingEnd = max( g_colName.start, g_colHp.start - gap );
	g_teamHeadingEnd = max( g_colName.start, g_colKills.start - gap );
}

inline int NAME_POS_START()		{ return g_colName.start; }
inline int NAME_POS_END()		{ return g_colName.end; }
inline int ATTRIB_POS_START()	{ return g_colAttrib.start; }
inline int ATTRIB_POS_END()		{ return g_colAttrib.end; }
inline int HP_POS_START()		{ return g_colHp.start; }
inline int HP_POS_END()			{ return g_colHp.end; }
inline int MONEY_POS_START()	{ return g_colMoney.start; }
inline int MONEY_POS_END()		{ return g_colMoney.end; }
inline int KILLS_POS_START()	{ return g_colKills.start; }
inline int KILLS_POS_END()		{ return g_colKills.end; }
inline int DEATHS_POS_START()	{ return g_colDeaths.start; }
inline int DEATHS_POS_END()		{ return g_colDeaths.end; }
inline int PING_POS_START()		{ return g_colPing.start; }
inline int PING_POS_END()		{ return g_colPing.end; }

//#include "vgui_TeamFortressViewport.h"

DECLARE_MESSAGE(m_Scoreboard, ScoreInfo)
DECLARE_MESSAGE(m_Scoreboard, TeamScore)
DECLARE_MESSAGE(m_Scoreboard, TeamInfo)
DECLARE_COMMAND(m_Scoreboard, ShowScores)
DECLARE_COMMAND(m_Scoreboard, HideScores)
DECLARE_COMMAND(m_Scoreboard, ShowScoreboard2)
DECLARE_COMMAND(m_Scoreboard, HideScoreboard2)

int CHudScoreboard :: Init( void )
{
	gHUD.AddHudElem( this );

	// Hook messages & commands here
	HOOK_COMMAND( "+showscores", ShowScores );
	HOOK_COMMAND( "-showscores", HideScores );
	HOOK_COMMAND( "showscoreboard2", ShowScoreboard2 );
	HOOK_COMMAND( "hidescoreboard2", HideScoreboard2 );

	HOOK_MESSAGE( ScoreInfo );
	HOOK_MESSAGE( TeamScore );
	HOOK_MESSAGE( TeamInfo );

	InitHUDData();

	cl_showpacketloss = CVAR_CREATE( "cl_showpacketloss", "0", FCVAR_ARCHIVE );
	cl_showplayerversion = CVAR_CREATE( "cl_showplayerversion", "0", 0 );

	return 1;
}


int CHudScoreboard :: VidInit( void )
{
	LeavePlayerMenuMode();
	xstart = ScreenWidth * 0.125f;
	xend = ScreenWidth - xstart;
	ystart = 100;
	yend = ScreenHeight - ystart;
	m_bForceDraw = false;

	// Load sprites here
	return 1;
}

void CHudScoreboard :: InitHUDData( void )
{
	UserCmd_HideScores();
	memset( g_PlayerExtraInfo, 0, sizeof g_PlayerExtraInfo );
	m_iLastKilledBy = 0;
	m_fLastKillTime = 0;
	m_iPlayerNum = 0;
	m_iNumTeams = 0;
	m_flShowscoresStart = gHUD.m_flTime;
	memset( g_TeamInfo, 0, sizeof g_TeamInfo );

	for ( int i = 1; i <= MAX_PLAYERS; i++ )
	{
		g_PlayerExtraInfo[i].sb_health = -1;
		g_PlayerExtraInfo[i].sb_account = -1;
	}

	m_iFlags &= ~HUD_DRAW;  // starts out inactive

	m_iFlags |= HUD_INTERMISSION; // is always drawn during an intermission
}

bool CHudScoreboard :: ShouldDrawScoreboard() const
{
	if( m_bForceDraw )
		return true;

	if( m_bShowscoresHeld || gHUD.m_Health.m_iHealth <= 0 || gHUD.m_iIntermission )
		return true;

	return false;
}

static bool HasSteamProfile( unsigned long long steamId )
{
	// Public universe, individual account, nonzero account number.
	return ( steamId >> 56 ) == 1 && ( ( steamId >> 52 ) & 0xf ) == 1 &&
		static_cast<unsigned int>( steamId ) != 0;
}

static bool IsBotPlayer( int playerIndex )
{
	const char* bot = gEngfuncs.PlayerInfo_ValueForKey( playerIndex, "*bot" );
	return bot && atoi( bot ) > 0;
}

static bool GetVoiceMuteId( int playerIndex, const hud_player_info_t& info, char outId[16] )
{
	if ( info.thisplayer || IsBotPlayer( playerIndex ) ||
		playerIndex < 1 || playerIndex > VOICE_MAX_PLAYERS ||
		!GetClientVoiceMgr() || !gEngfuncs.GetPlayerUniqueID )
		return false;

	return gEngfuncs.GetPlayerUniqueID( playerIndex, outId ) != 0;
}

static bool IsSafeSpectateName( const char* name )
{
	if ( !name || !name[0] )
		return false;
	for ( const unsigned char* p = reinterpret_cast<const unsigned char*>( name ); *p; ++p )
	{
		if ( *p < 0x20 || *p == '"' || *p == ';' )
			return false;
	}
	return true;
}

static bool CanSpectatePlayer( int playerIndex, const hud_player_info_t& info )
{
	if ( !g_iUser1 || info.thisplayer || playerIndex < 1 || playerIndex > MAX_PLAYERS ||
		playerIndex == g_iUser2 || g_PlayerExtraInfo[playerIndex].dead )
		return false;
	const int team = g_PlayerExtraInfo[playerIndex].teamnumber;
	if ( team != TEAM_TERRORIST && team != TEAM_CT )
		return false;
	return ( gEngfuncs.IsSpectateOnly && gEngfuncs.IsSpectateOnly() ) || IsSafeSpectateName( info.name );
}

bool CHudScoreboard :: MatchesSelectedPlayer( const hud_player_info_t& player ) const
{
	if ( m_selectedPlayer < 1 || m_selectedPlayer >= MAX_PLAYERS ||
		!player.name || !player.name[0] )
		return false;
	if ( m_selectedHasSteamProfile && player.m_nSteamID != m_selectedSteamId )
		return false;
	if ( m_selectedCanMuteVoice )
	{
		char currentVoiceId[16]{};
		if ( !GetVoiceMuteId( m_selectedPlayer, player, currentVoiceId ) ||
			memcmp( currentVoiceId, m_selectedVoiceId, sizeof( currentVoiceId ) ) != 0 )
			return false;
	}
	if ( m_selectedCanSpectate )
	{
		if ( !CanSpectatePlayer( m_selectedPlayer, player ) )
			return false;
		if ( !m_selectedHasSteamProfile && !m_selectedCanMuteVoice &&
			strcmp( player.name, m_selectedPlayerName ) != 0 )
			return false;
	}
	return m_selectedHasSteamProfile || m_selectedCanMuteVoice || m_selectedCanSpectate;
}

bool CHudScoreboard :: CanUsePlayerMenu() const
{
	return m_bShowscoresHeld && !m_bForceDraw && !gHUD.m_Menu.m_fMenuDisplayed &&
		gHUD.m_pCvarDraw && gHUD.m_pCvarDraw->value && !( gHUD.m_iHideHUDDisplay & HIDEHUD_ALL );
}

bool CHudScoreboard :: EnterPlayerMenuMode()
{
	if ( m_playerMenuMode || !CanUsePlayerMenu() || !CS16VGUI_SetScoreboardCursorVisible( 1 ) )
		return false;

	memset( m_playerMenuRows, 0, sizeof( m_playerMenuRows ) );
	m_playerMenuMode = true;
	return true;
}

bool CHudScoreboard :: LeavePlayerMenuMode()
{
	if ( !m_playerMenuMode )
		return false;

	m_playerMenuMode = false;
	m_selectedPlayer = 0;
	m_selectedSteamId = 0;
	m_selectedHasSteamProfile = false;
	m_selectedCanMuteVoice = false;
	m_selectedCanSpectate = false;
	memset( m_selectedVoiceId, 0, sizeof( m_selectedVoiceId ) );
	memset( m_selectedPlayerName, 0, sizeof( m_selectedPlayerName ) );
	m_muteAllButton = {};
	m_muteEnemiesButton = {};
	m_menuActionCount = 0;
	m_pointerX = m_pointerY = -1;
	CS16VGUI_SetScoreboardCursorVisible( 0 );
	return true;
}

int CHudScoreboard :: PlayerAtCursor( int x, int y ) const
{
	if ( x < xstart || x >= xend )
		return 0;

	for ( int player = 1; player < MAX_PLAYERS; ++player )
	{
		const PlayerMenuRow& row = m_playerMenuRows[player];
		if ( ( row.hasSteamProfile || row.canMuteVoice || row.canSpectate ) &&
			y >= row.top && y < row.bottom )
			return player;
	}
	return 0;
}

static void PrintScoreboardStatus(const char* token)
{
	char legacy[256];
	gEngfuncs.pfnCenterPrint(CS16_LegacyHudText(CS16_Localize(token), legacy, sizeof(legacy)));
}

void CHudScoreboard :: PlayerMenuClick( int x, int y, bool rightButton )
{
	if ( !m_playerMenuMode )
		return;
	if ( !CanUsePlayerMenu() )
	{
		LeavePlayerMenuMode();
		return;
	}

	if ( m_selectedPlayer )
	{
		hud_player_info_t player{};
		GetPlayerInfo( m_selectedPlayer, &player );
		const bool currentPlayer = MatchesSelectedPlayer( player );
		if ( !rightButton && currentPlayer && m_menuActionCount > 0 && m_menuRowHeight > 0 &&
			x >= m_menuLeft && x < m_menuLeft + m_menuWidth &&
			y >= m_menuTop && y < m_menuTop + ( 1 + m_menuActionCount ) * m_menuRowHeight )
		{
			const int row = ( y - m_menuTop ) / m_menuRowHeight;
			if ( row >= 1 && row <= m_menuActionCount )
			{
				const int action = m_menuActions[row - 1];
				if ( action == ActionOpenSteamProfile )
				{
					const unsigned long long steamId = m_selectedSteamId;
					UserCmd_HideScores();
					if ( !CS16Steam_OpenProfile( steamId ) )
						PrintScoreboardStatus( "#CS16_Scoreboard_OpenProfileFailed" );
				}
				else if ( action == ActionCopyProfileLink )
				{
					const bool copied = CS16Steam_CopyProfileLink( m_selectedSteamId );
					m_selectedPlayer = 0;
					m_menuActionCount = 0;
					PrintScoreboardStatus( copied ? "#CS16_Scoreboard_LinkCopied" : "#CS16_Scoreboard_CopyLinkFailed" );
				}
				else if ( action == ActionCopySteamId )
				{
					const bool copied = CS16Steam_CopySteamId( m_selectedSteamId );
					m_selectedPlayer = 0;
					m_menuActionCount = 0;
					PrintScoreboardStatus( copied ? "#CS16_Scoreboard_IdCopied" : "#CS16_Scoreboard_CopyIdFailed" );
				}
				else if ( action == ActionToggleVoiceMute )
				{
					CVoiceStatus* const voice = GetClientVoiceMgr();
					const bool mute = voice && !voice->IsPlayerIndividuallyBlocked( m_selectedPlayer );
					if ( voice )
						voice->SetPlayerBlockedState( m_selectedPlayer, mute );
					const bool applied = voice && voice->IsPlayerIndividuallyBlocked( m_selectedPlayer ) == mute;
					const bool chatMuted = voice && voice->IsChatMuteEnabled();
					m_selectedPlayer = 0;
					m_menuActionCount = 0;
					PrintScoreboardStatus( applied
						? ( chatMuted
							? ( mute ? "#CS16_Scoreboard_PlayerMuted" : "#CS16_Scoreboard_PlayerUnmuted" )
							: ( mute ? "#CS16_Scoreboard_VoiceMuted" : "#CS16_Scoreboard_VoiceUnmuted" ) )
						: "#CS16_Scoreboard_MuteFailed" );
				}
				else if ( action == ActionSpectatePlayer )
				{
					const int target = m_selectedPlayer;
					UserCmd_HideScores();
					if ( !gHUD.m_Spectator.SpectatePlayer( target ) )
						PrintScoreboardStatus( "#CS16_Scoreboard_SpectateFailed" );
				}
			}
			return;
		}
		m_selectedPlayer = 0;
		m_menuActionCount = 0;
	}

	if ( rightButton )
		return;

	if ( m_muteAllButton.Contains( x, y ) )
	{
		CVoiceStatus* const voice = GetClientVoiceMgr();
		if ( voice )
		{
			const bool mute = !voice->IsAllVoiceMuted();
			voice->SetMuteAllVoice( mute );
			PrintScoreboardStatus( mute ? "#CS16_Scoreboard_AllMuted" : "#CS16_Scoreboard_AllUnmuted" );
		}
		return;
	}
	if ( m_muteEnemiesButton.Contains( x, y ) )
	{
		CVoiceStatus* const voice = GetClientVoiceMgr();
		if ( voice )
		{
			const bool mute = !voice->IsEnemyVoiceMuted();
			voice->SetEnemyVoiceMuted( mute );
			PrintScoreboardStatus( mute ? "#CS16_Scoreboard_EnemiesMuted" : "#CS16_Scoreboard_EnemiesUnmuted" );
		}
		return;
	}

	const int player = PlayerAtCursor( x, y );
	if ( !player )
		return;

	hud_player_info_t info{};
	GetPlayerInfo( player, &info );
	const PlayerMenuRow& rowInfo = m_playerMenuRows[player];
	if ( !info.name || !info.name[0] )
		return;
	if ( rowInfo.hasSteamProfile && info.m_nSteamID != rowInfo.steamId )
		return;

	char currentVoiceId[16]{};
	if ( rowInfo.canMuteVoice &&
		( !GetVoiceMuteId( player, info, currentVoiceId ) ||
			memcmp( currentVoiceId, rowInfo.voiceId, sizeof( currentVoiceId ) ) != 0 ) )
		return;

	if ( rowInfo.canSpectate && !CanSpectatePlayer( player, info ) )
		return;

	if ( !rowInfo.hasSteamProfile && !rowInfo.canMuteVoice && !rowInfo.canSpectate )
		return;

	m_selectedPlayer = player;
	m_selectedSteamId = rowInfo.hasSteamProfile ? info.m_nSteamID : 0;
	m_selectedHasSteamProfile = rowInfo.hasSteamProfile;
	m_selectedCanMuteVoice = rowInfo.canMuteVoice;
	m_selectedCanSpectate = rowInfo.canSpectate;
	if ( rowInfo.canMuteVoice )
		memcpy( m_selectedVoiceId, currentVoiceId, sizeof( m_selectedVoiceId ) );
	else
		memset( m_selectedVoiceId, 0, sizeof( m_selectedVoiceId ) );
	strncpy( m_selectedPlayerName, info.name, sizeof( m_selectedPlayerName ) - 1 );
	m_selectedPlayerName[sizeof( m_selectedPlayerName ) - 1] = '\0';
	m_menuLeft = x + 8;
	m_menuTop = y + 8;
	m_menuRowHeight = 0;
	m_menuActionCount = 0;
}

void CHudScoreboard :: DrawScoreboardToolbar()
{
	m_muteAllButton = {};
	m_muteEnemiesButton = {};
	if ( !m_playerMenuMode )
		return;

	CVoiceStatus* const voice = GetClientVoiceMgr();
	if ( !voice )
		return;

	const bool allMuted = voice->IsAllVoiceMuted();
	const bool enemiesMuted = voice->IsEnemyVoiceMuted();
	const char* const muteAllLabel = CS16_Localize(allMuted ? "#CS16_Scoreboard_UnmuteAll" : "#CS16_Scoreboard_MuteAll");
	const char* const muteEnemiesLabel = CS16_Localize(enemiesMuted ? "#CS16_Scoreboard_UnmuteEnemies" : "#CS16_Scoreboard_MuteEnemies");

	int allTextW = 0, allTextH = 0;
	int enemiesTextW = 0, enemiesTextH = 0;
	char allDisplay[128], enemiesDisplay[128];
	if ( !CS16VGUI2_GetHudStringSize( CS16_LegacyHudText( muteAllLabel, allDisplay, sizeof(allDisplay) ),
			&allTextW, &allTextH ) ||
		!CS16VGUI2_GetHudStringSize( CS16_LegacyHudText( muteEnemiesLabel, enemiesDisplay, sizeof(enemiesDisplay) ),
			&enemiesTextW, &enemiesTextH ) )
		return;

	const int padX = 8;
	const int gap = 6;
	const int textHeight = max( allTextH, enemiesTextH );
	const int barHeight = textHeight + 8;
	const int barTop = ( ystart >= barHeight + 6 ) ? ( ystart - barHeight - 4 ) : ( yend - barHeight - 4 );
	if ( barTop < 2 || barTop + barHeight > ScreenHeight - 2 )
		return;

	const int enemiesWidth = enemiesTextW + 2 * padX;
	const int allWidth = allTextW + 2 * padX;
	if ( xend - xstart < enemiesWidth + allWidth + gap )
		return;

	m_muteEnemiesButton = { xend - enemiesWidth, barTop, xend, barTop + barHeight };
	m_muteAllButton = { m_muteEnemiesButton.left - gap - allWidth, barTop, m_muteEnemiesButton.left - gap, barTop + barHeight };

	auto drawButton = [&]( const ToolbarButton& btn, const char* label, bool active )
	{
		const bool hovered = !m_selectedPlayer && btn.Contains( m_pointerX, m_pointerY );
		const int width = btn.right - btn.left;
		const int height = btn.bottom - btn.top;
		if ( active )
		{
			CS16VGUI2_DrawHudOverlayRect( btn.left, btn.top, width, height, 220, 75, 70, 255 );
			CS16VGUI2_DrawHudOverlayRect( btn.left + 1, btn.top + 1, width - 2, height - 2,
				hovered ? 110 : 70, hovered ? 34 : 22, hovered ? 30 : 20, 245 );
			DrawUtils::DrawHudOverlayString( btn.left + padX, btn.top + ( height - textHeight ) / 2,
				btn.right - padX, label, 255, 195, 185 );
		}
		else
		{
			CS16VGUI2_DrawHudOverlayRect( btn.left, btn.top, width, height, 255, 140, 0, 255 );
			CS16VGUI2_DrawHudOverlayRect( btn.left + 1, btn.top + 1, width - 2, height - 2,
				hovered ? 150 : 12, hovered ? 83 : 9, hovered ? 0 : 5, hovered ? 170 : 240 );
			DrawUtils::DrawHudOverlayString( btn.left + padX, btn.top + ( height - textHeight ) / 2,
				btn.right - padX, label, 255, 215, 155 );
		}
	};

	drawButton( m_muteAllButton, muteAllLabel, allMuted );
	drawButton( m_muteEnemiesButton, muteEnemiesLabel, enemiesMuted );
}

void CHudScoreboard :: DrawPlayerMenu()
{
	if ( !m_selectedPlayer )
		return;
	if ( m_selectedPlayer < 1 || m_selectedPlayer >= MAX_PLAYERS )
	{
		m_selectedPlayer = 0;
		m_menuActionCount = 0;
		return;
	}

	const PlayerMenuRow& cached = m_playerMenuRows[m_selectedPlayer];
	if ( cached.hasSteamProfile != m_selectedHasSteamProfile ||
		( m_selectedHasSteamProfile && cached.steamId != m_selectedSteamId ) ||
		cached.canMuteVoice != m_selectedCanMuteVoice ||
		( m_selectedCanMuteVoice && memcmp( cached.voiceId, m_selectedVoiceId, sizeof( m_selectedVoiceId ) ) != 0 ) ||
		cached.canSpectate != m_selectedCanSpectate )
	{
		m_selectedPlayer = 0;
		m_menuActionCount = 0;
		return;
	}

	hud_player_info_t player{};
	GetPlayerInfo( m_selectedPlayer, &player );
	if ( !MatchesSelectedPlayer( player ) )
	{
		m_selectedPlayer = 0;
		m_menuActionCount = 0;
		return;
	}

	const char* labels[5]{};
	int count = 0;
	if ( m_selectedHasSteamProfile )
	{
		m_menuActions[count] = ActionOpenSteamProfile;
		labels[count++] = CS16_Localize("#CS16_Scoreboard_OpenProfile");
		m_menuActions[count] = ActionCopyProfileLink;
		labels[count++] = CS16_Localize("#CS16_Scoreboard_CopyLink");
		m_menuActions[count] = ActionCopySteamId;
		labels[count++] = CS16_Localize("#CS16_Scoreboard_CopyId");
	}
	if ( m_selectedCanMuteVoice )
	{
		CVoiceStatus* const voice = GetClientVoiceMgr();
		const bool muted = voice && voice->IsPlayerIndividuallyBlocked( m_selectedPlayer );
		const bool chatMuted = voice && voice->IsChatMuteEnabled();
		m_menuActions[count] = ActionToggleVoiceMute;
		labels[count++] = CS16_Localize(chatMuted
			? ( muted ? "#CS16_Scoreboard_UnmutePlayer" : "#CS16_Scoreboard_MutePlayer" )
			: ( muted ? "#CS16_Scoreboard_UnmuteVoice" : "#CS16_Scoreboard_MuteVoice" ));
	}
	if ( m_selectedCanSpectate )
	{
		m_menuActions[count] = ActionSpectatePlayer;
		labels[count++] = CS16_Localize("#CS16_Scoreboard_Spectate");
	}
	m_menuActionCount = count;
	if ( count <= 0 )
	{
		m_selectedPlayer = 0;
		return;
	}

	const int inset = 8;
	int maxContentWidth = 0;
	int textHeight = 0;
	int nameWidth = 0;
	char display[256];
	if ( CS16VGUI2_GetHudStringSize( CS16_LegacyHudText( player.name, display, sizeof(display) ),
		&nameWidth, &textHeight ) )
		maxContentWidth = min( nameWidth, 220 );
	for ( int i = 0; i < count; ++i )
	{
		int itemWidth = 0;
		int itemHeight = 0;
		if ( !CS16VGUI2_GetHudStringSize( CS16_LegacyHudText( labels[i], display, sizeof(display) ),
			&itemWidth, &itemHeight ) )
			return;
		maxContentWidth = max( maxContentWidth, itemWidth );
		textHeight = max( textHeight, itemHeight );
	}

	m_menuWidth = min( ScreenWidth - 2 * inset, 2 * inset + maxContentWidth );
	m_menuRowHeight = textHeight + 10;
	const int height = ( 1 + count ) * m_menuRowHeight;
	m_menuLeft = max( inset, min( m_menuLeft, ScreenWidth - m_menuWidth - inset ) );
	m_menuTop = max( inset, min( m_menuTop, ScreenHeight - height - inset ) );
	const int right = m_menuLeft + m_menuWidth;
	const int textOffset = ( m_menuRowHeight - textHeight ) / 2;

	CS16VGUI2_DrawHudOverlayRect( m_menuLeft, m_menuTop, m_menuWidth, height, 255, 140, 0, 255 );
	CS16VGUI2_DrawHudOverlayRect( m_menuLeft + 1, m_menuTop + 1, m_menuWidth - 2, height - 2, 12, 9, 5, 255 );
	DrawUtils::DrawHudOverlayString( m_menuLeft + inset, m_menuTop + textOffset, right - inset,
		player.name, 255, 173, 67 );
	CS16VGUI2_DrawHudOverlayRect( m_menuLeft + 1, m_menuTop + m_menuRowHeight, m_menuWidth - 2, 1, 148, 82, 0, 220 );
	for ( int i = 0; i < count; ++i )
	{
		const int top = m_menuTop + ( i + 1 ) * m_menuRowHeight;
		if ( m_pointerX >= m_menuLeft && m_pointerX < right &&
			m_pointerY >= top && m_pointerY < top + m_menuRowHeight )
			CS16VGUI2_DrawHudOverlayRect( m_menuLeft + 1, top + 1, m_menuWidth - 2, m_menuRowHeight - 2, 150, 83, 0, 154 );
		DrawUtils::DrawHudOverlayString( m_menuLeft + inset, top + textOffset, right - inset,
			labels[i], 255, 215, 155 );
	}
}

static constexpr int ScoreboardEdgeMargin = 2;
static constexpr int ScoreboardBottomPadding = 5;
static constexpr int ScoreboardPlayerGap = 2;

static void FillScoreboardRect( int x, int y, int wide, int tall, int r, int g, int b, int a )
{
	if ( !CS16VGUI2_QueueScoreboardRect( x, y, wide, tall, r, g, b, a ) )
	{
		if ( a == 255 )
			FillRGBA( x, y, wide, tall, r, g, b, a );
		else
			FillRGBABlend( x, y, wide, tall, r, g, b, a );
	}
}

struct ScoreboardSpacing
{
	int rowHeight;
	int headerHeight;
	int teamHeadingHeight;
	int sectionGap;

	int Height( int players, int teams, int sectionGaps ) const
	{
		return headerHeight + players * rowHeight + teams * teamHeadingHeight +
			sectionGaps * sectionGap + ScoreboardBottomPadding;
	}
};

static ScoreboardSpacing FitScoreboard( int availableHeight, int textHeight,
	int players, int teams, int sectionGaps, bool avatars )
{
	const int preferredRow = max( avatars ? 22 : 17, textHeight + ScoreboardPlayerGap + 2 );
	const ScoreboardSpacing padding = { 0, 7, 2, 1 };
	const int textRows = 1 + players + teams;
	const int row = min( preferredRow, max( textHeight,
		( availableHeight - padding.Height( players, teams, sectionGaps ) ) / textRows ) );
	return { row, row + padding.headerHeight, row + padding.teamHeadingHeight, padding.sectionGap };
}

int CHudScoreboard :: Draw( float flTime )
{
	if( !ShouldDrawScoreboard( ))
		return 1;

	if( !m_bForceDraw )
	{
		xstart     = 0.125f * ScreenWidth;
		xend       = ScreenWidth - xstart;
		m_colors.r = 0;
		m_colors.g = 0;
		m_colors.b = 0;
		m_colors.a = 153;
		m_bDrawStroke = true;
	}

	return DrawScoreboard(flTime);
}

int CHudScoreboard :: DrawScoreboard( float fTime )
{
	if ( m_playerMenuMode )
	{
		if ( !CanUsePlayerMenu() || !CS16VGUI2_GetCursorPosition( &m_pointerX, &m_pointerY ) )
			LeavePlayerMenuMode();
		memset( m_playerMenuRows, 0, sizeof( m_playerMenuRows ) );
	}
	GetAllPlayersInfo();
	int playerCount = 0;
	for ( int i = 1; i < MAX_PLAYERS; ++i )
		playerCount += g_PlayerInfoList[i].name && g_PlayerInfoList[i].name[0];

	int teamCount = 0;
	int teamPlayers = 0;
	if ( gHUD.m_Teamplay )
	{
		teamPlayers = UpdateTeamScores();
		for ( int i = 1; i <= m_iNumTeams; ++i )
			teamCount += g_TeamInfo[i].players > 0;
	}
	const bool hasUnassigned = playerCount > teamPlayers;
	const int sectionGaps = max( 0, teamCount + ( hasUnassigned ? 1 : 0 ) - 1 );
	const int textHeight = max( 1, DrawUtils::HudTextTall() );
	const int availableHeight = m_bForceDraw ? yend - ystart : ScreenHeight - 2 * ScoreboardEdgeMargin;
	const ScoreboardSpacing spacing = FitScoreboard( availableHeight, textHeight,
		playerCount, teamCount, sectionGaps, CS16_HudStyleModern( CS16_HUD_SCOREBOARD ) );
	if ( !m_bForceDraw )
	{
		const int height = min( availableHeight, spacing.Height( playerCount, teamCount, sectionGaps ) );
		ystart = min( 90, max( ScoreboardEdgeMargin, ( ScreenHeight - height ) / 2 ) );
		yend = ScreenHeight - ystart;
	}
	if ( yend - ystart < textHeight + 7 || xend <= xstart )
		return 1;

//	Packetloss removed on Kelly 'shipping nazi' Bailey's orders
//	if ( cl_showpacketloss && cl_showpacketloss->value && ( ScreenWidth >= 400 ) )
//	{
//		can_show_packetloss = 1;
//	}

	ComputeScoreColumns();

	// print the heading line

	const bool layered = !m_bForceDraw && CS16VGUI2_BeginHudScoreboard();
	if ( layered )
	{
		const int wide = xend - xstart;
		const int tall = yend - ystart;
		FillScoreboardRect( xstart, ystart, wide, tall, m_colors.r, m_colors.g, m_colors.b, m_colors.a );
		FillScoreboardRect( xstart, ystart, wide, 1, 255, 140, 0, 255 );
		FillScoreboardRect( xstart, yend - 1, wide, 1, 255, 140, 0, 255 );
		FillScoreboardRect( xstart, ystart + 1, 1, tall - 2, 255, 140, 0, 255 );
		FillScoreboardRect( xend - 1, ystart + 1, 1, tall - 2, 255, 140, 0, 255 );
	}
	else
		DrawUtils::DrawRectangle( xstart, ystart, xend - xstart, yend - ystart,
			m_colors.r, m_colors.g, m_colors.b, m_colors.a, m_bDrawStroke );

	const int separatorOffset = max( textHeight + 5,
		min( 2 * spacing.rowHeight, spacing.headerHeight - 2 ) );
	const int ypos = ystart + max( 5, ( separatorOffset - textHeight ) / 2 );

	const char *heading = gHUD.m_Teamplay ? "TEAMS" : "PLAYERS";
	if( gHUD.m_szServerName[0] )
	{
		char serverHeading[sizeof( "PLAYERS SERVER: " ) + sizeof( gHUD.m_szServerName ) - 1];
		snprintf( serverHeading, sizeof( serverHeading ), "%s SERVER: %s", heading, gHUD.m_szServerName );
		if( fTime < m_flShowscoresStart )
			m_flShowscoresStart = fTime;
		const float heldTime = m_bShowscoresHeld && !m_bForceDraw ? fTime - m_flShowscoresStart : 0.0f;
		const size_t prefixLength = strlen( heading ) + sizeof( " SERVER: " ) - 1;
		DrawUtils::DrawHudStringMarquee( NAME_POS_START(), ypos, g_scoreHeadingEnd, serverHeading,
			prefixLength, heldTime, 255, 140, 0 );
	}
	else
		DrawUtils::DrawHudString( NAME_POS_START(), ypos, g_scoreHeadingEnd, heading, 255, 140, 0 );

	DrawUtils::DrawHudStringReverse( HP_POS_END(), ypos, HP_POS_START(), "HP", 255, 140, 0 );
	DrawUtils::DrawHudString( MONEY_POS_START(), ypos, MONEY_POS_END(), "MONEY", 255, 140, 0 );
	DrawUtils::DrawHudStringReverse( KILLS_POS_END(), ypos, KILLS_POS_START(), "KILLS", 255, 140, 0 );
	DrawUtils::DrawHudStringReverse( DEATHS_POS_END(), ypos, DEATHS_POS_START(), "DEATHS", 255, 140, 0 );
	DrawUtils::DrawHudStringReverse( PING_POS_END(), ypos, PING_POS_START(), "PING", 255, 140, 0 );

	const int separatorY = ystart + separatorOffset;
	FillScoreboardRect( xstart, separatorY, xend - xstart, 1, 255, 140, 0, 255 );

	int nextRowY = ystart + spacing.headerHeight;
	if ( teamCount > 0 )
		nextRowY = DrawTeams( nextRowY, spacing.rowHeight, textHeight, spacing.teamHeadingHeight, spacing.sectionGap );
	if ( hasUnassigned )
		DrawPlayers( nextRowY + ( teamCount > 0 ? spacing.sectionGap : 0 ), spacing.rowHeight, textHeight );
	if ( layered )
		CS16VGUI2_EndHudScoreboard();
	if ( m_playerMenuMode )
	{
		DrawScoreboardToolbar();
		DrawPlayerMenu();
	}
	return 1;
}

int CHudScoreboard :: UpdateTeamScores()
{
	// clear out team scores
	for ( int i = 1; i <= m_iNumTeams; i++ )
	{
		if ( !g_TeamInfo[i].scores_overriden )
			g_TeamInfo[i].frags = g_TeamInfo[i].deaths = 0;
		g_TeamInfo[i].sumping = 0;
		g_TeamInfo[i].players = 0;
		g_TeamInfo[i].already_drawn = FALSE;
	}

	int teamPlayers = 0;
	// Recalculate team totals before measuring the table.
	for ( int i = 1; i < MAX_PLAYERS; i++ )
	{
		if ( !g_PlayerInfoList[i].name || !g_PlayerInfoList[i].name[0] )
			continue; // empty player slot, skip

		if ( g_PlayerExtraInfo[i].teamname[0] == 0 )
			continue; // skip over players who are not in a team

		// find what team this player is in
		int j;
		for ( j = 1; j <= m_iNumTeams; j++ )
		{
			if ( !stricmp( g_PlayerExtraInfo[i].teamname, g_TeamInfo[j].name ) )
				break;
		}

		if ( j > m_iNumTeams )  // player is not in a team, skip to the next guy
			continue;

		if ( !g_TeamInfo[j].scores_overriden )
		{
			g_TeamInfo[j].frags += g_PlayerExtraInfo[i].frags;
			g_TeamInfo[j].deaths += g_PlayerExtraInfo[i].deaths;
		}

		g_TeamInfo[j].sumping += g_PlayerInfoList[i].ping;

		if ( g_PlayerInfoList[i].thisplayer )
			g_TeamInfo[j].ownteam = TRUE;
		else
			g_TeamInfo[j].ownteam = FALSE;

		g_TeamInfo[j].players++;
		++teamPlayers;
	}
	return teamPlayers;
}

int CHudScoreboard :: DrawTeams( int ypos, int rowHeight, int textHeight, int headingHeight, int sectionGap )
{
	bool firstTeam = true;
	int iSpectatorPos = -1;

	while( true )
	{
		int highest_frags = -99999; int lowest_deaths = 99999;
		int best_team = 0;

		for ( int i = 1; i <= m_iNumTeams; i++ )
		{
			// don't draw team without players
			if ( g_TeamInfo[i].players <= 0 )
				continue;

			if (!strnicmp(g_TeamInfo[i].name, "SPECTATOR", MAX_TEAM_NAME))
			{
				iSpectatorPos = i;
				continue;
			}

			if ( !g_TeamInfo[i].already_drawn && g_TeamInfo[i].frags >= highest_frags )
			{
				if ( g_TeamInfo[i].frags > highest_frags || g_TeamInfo[i].deaths < lowest_deaths )
				{
					best_team = i;
					lowest_deaths = g_TeamInfo[i].deaths;
					highest_frags = g_TeamInfo[i].frags;
				}
			}
		}

		// draw the best team on the scoreboard
		if ( !best_team )
		{
			// if spectators is found and still not drawn
			if( iSpectatorPos != -1 && g_TeamInfo[iSpectatorPos].already_drawn == FALSE )
				best_team = iSpectatorPos;
			else break;
		}
		// draw out the best team
		team_info_t *team_info = &g_TeamInfo[best_team];

		// don't draw team without players
		if ( team_info->players <= 0 )
			continue;

		if ( !firstTeam )
			ypos += sectionGap;
		firstTeam = false;
		if ( ypos + headingHeight + rowHeight > yend - ScoreboardBottomPadding )
			return yend;

		int r, g, b;
		char teamName[64];
		const int textY = ypos + ( headingHeight - 2 - textHeight ) / 2;

		GetTeamColor( r, g, b, team_info->teamnumber );
		switch( team_info->teamnumber )
		{
		case TEAM_TERRORIST:
			snprintf(teamName, sizeof(teamName), "Terrorists   -   %i players", team_info->players);
			DrawUtils::DrawHudNumberString( KILLS_POS_END(), textY, KILLS_POS_START(), team_info->frags, r, g, b );
			break;
		case TEAM_CT:
			snprintf(teamName, sizeof(teamName), "Counter-Terrorists   -   %i players", team_info->players);
			DrawUtils::DrawHudNumberString( KILLS_POS_END(), textY, KILLS_POS_START(), team_info->frags, r, g, b );
			break;
		case TEAM_SPECTATOR:
		case TEAM_UNASSIGNED:
			strncpy( teamName, "Spectators", sizeof(teamName) );
			break;
		}

		DrawUtils::DrawHudString( NAME_POS_START(), textY, g_teamHeadingEnd, teamName, r, g, b );
		DrawUtils::DrawHudNumberString( PING_POS_END(), textY, PING_POS_START(), team_info->sumping / team_info->players, r, g, b );

		team_info->already_drawn = TRUE;  // set the already_drawn to be TRUE, so this team won't get drawn again

		ypos += headingHeight;
		FillScoreboardRect( xstart, ypos - 2, xend - xstart, 1, r, g, b, 255 );
		ypos = DrawPlayers( ypos, rowHeight, textHeight, 10, team_info->name );
	}

	return ypos;
}

int CHudScoreboard :: DrawPlayers( int ypos, int rowHeight, int textHeight, int nameoffset, const char *team )
{
	const int rowGap = min( ScoreboardPlayerGap, max( 0, rowHeight - textHeight - 2 ) );
	const int contentHeight = rowHeight - rowGap;
	// draw the players, in order,  and restricted to team if set
	while ( ypos + rowHeight <= yend - ScoreboardBottomPadding )
	{
		// Find the top ranking player
		int highest_frags = -99999;	int lowest_deaths = 99999;
		int best_player = 0;

		for ( int i = 1; i < MAX_PLAYERS; i++ )
		{
			if ( g_PlayerInfoList[i].name && g_PlayerInfoList[i].name[0] &&
				g_PlayerExtraInfo[i].frags >= highest_frags )
			{
				if ( !(team && stricmp(g_PlayerExtraInfo[i].teamname, team)) )  // make sure it is the specified team
				{
					extra_player_info_t *pl_info = &g_PlayerExtraInfo[i];
					if ( pl_info->frags > highest_frags || pl_info->deaths < lowest_deaths )
					{
						best_player = i;
						lowest_deaths = pl_info->deaths;
						highest_frags = pl_info->frags;
					}
				}
			}
		}

		if ( !best_player )
			break;

		// draw out the best player
		hud_player_info_t *pl_info = &g_PlayerInfoList[best_player];
		const int contentY = ypos + rowGap / 2;
		const int textY = contentY + ( contentHeight - textHeight ) / 2;

		int r = 255, g = 255, b = 255;
		float *colors = GetClientColor( best_player );
		r *= colors[0];
		g *= colors[1];
		b *= colors[2];
		const bool isDead = g_PlayerExtraInfo[best_player].dead;
		if( isDead )
		{
			r = max( 35, (int)(r * 0.42f) );
			g = max( 35, (int)(g * 0.42f) );
			b = max( 35, (int)(b * 0.42f) );
		}

		if(pl_info->thisplayer) // hey, it's me!
		{
			FillScoreboardRect( xstart, contentY, xend - xstart, contentHeight,
				255, 255, 255, isDead ? 7 : 15 );
		}

		char voiceId[16]{};
		const bool hasProfile = HasSteamProfile( pl_info->m_nSteamID );
		const bool canMute = GetVoiceMuteId( best_player, *pl_info, voiceId );
		const bool canSpectate = CanSpectatePlayer( best_player, *pl_info );
		if ( m_playerMenuMode && ( hasProfile || canMute || canSpectate ) )
		{
			PlayerMenuRow& menuRow = m_playerMenuRows[best_player];
			menuRow.steamId = hasProfile ? pl_info->m_nSteamID : 0;
			menuRow.hasSteamProfile = hasProfile;
			menuRow.canMuteVoice = canMute;
			menuRow.canSpectate = canSpectate;
			if ( canMute )
				memcpy( menuRow.voiceId, voiceId, sizeof( menuRow.voiceId ) );
			else
				memset( menuRow.voiceId, 0, sizeof( menuRow.voiceId ) );
			menuRow.top = contentY;
			menuRow.bottom = contentY + contentHeight;

			const bool isSelected = best_player == m_selectedPlayer &&
				( !m_selectedHasSteamProfile || pl_info->m_nSteamID == m_selectedSteamId ) &&
				( !m_selectedCanMuteVoice || memcmp( voiceId, m_selectedVoiceId, sizeof( voiceId ) ) == 0 ) &&
				( !m_selectedCanSpectate || ( canSpectate &&
					( m_selectedHasSteamProfile || m_selectedCanMuteVoice ||
						strcmp( pl_info->name, m_selectedPlayerName ) == 0 ) ) );
			if ( isSelected ||
				( !m_selectedPlayer && m_pointerX >= xstart && m_pointerX < xend &&
					m_pointerY >= contentY && m_pointerY < contentY + contentHeight ) )
				FillScoreboardRect( xstart + 1, contentY, xend - xstart - 2, contentHeight, 184, 112, 15, 92 );
		}

		CVoiceStatus* const voiceMgr = GetClientVoiceMgr();
		const bool isMuted = !pl_info->thisplayer && !IsBotPlayer( best_player ) && voiceMgr &&
			best_player <= VOICE_MAX_PLAYERS && voiceMgr->IsPlayerBlocked( best_player );

		int nameX = NAME_POS_START() + nameoffset;

		if( CS16_HudStyleModern( CS16_HUD_SCOREBOARD ) )
		{
			const int avatarSize = min( 20, contentHeight );
			const int avatarX = nameX;
			const int avatarY = contentY + ( contentHeight - avatarSize ) / 2;
			const bool talking = !isMuted && g_PlayerExtraInfo[best_player].talking;
			const int avatarR = isMuted ? 220 : ( talking ? 80 : r );
			const int avatarG = isMuted ? 75 : ( talking ? 220 : g );
			const int avatarB = isMuted ? 70 : ( talking ? 90 : b );
			FillScoreboardRect( avatarX, avatarY, avatarSize, avatarSize,
				avatarR, avatarG, avatarB, isDead ? 35 : 70 );
			CS16Steam_QueueAvatar( best_player, pl_info->m_nSteamID,
				avatarX, avatarY, avatarSize, isDead ? 105 : 255, gHUD.m_flTime );
			nameX = avatarX + avatarSize + 5;
		}

		int nameEnd = NAME_POS_END();
		if ( isMuted )
		{
			const char* const mutedLabel = CS16_Localize("#CS16_Scoreboard_Muted");
			const int mutedWidth = DrawUtils::HudStringLen( mutedLabel );
			if ( mutedWidth > 0 && nameEnd - nameX > mutedWidth + 32 )
			{
				DrawUtils::DrawHudStringReverse( nameEnd, textY, nameEnd - mutedWidth - 4,
					mutedLabel, isDead ? 140 : 230, isDead ? 60 : 95, isDead ? 55 : 85 );
				nameEnd -= mutedWidth + 8;
			}
		}

		DrawUtils::DrawHudString( nameX, textY,
			nameEnd, pl_info->name, r, g, b );

		if( cl_showplayerversion->value == 0.0f )
		{
			if( team && stricmp( team, "SPECTATOR" ))
			{
				// draw bomb( if player have the bomb )
				if( isDead )
					DrawUtils::DrawHudString( ATTRIB_POS_START(), textY, ATTRIB_POS_END(), "Dead", r, g, b );
				else if( g_PlayerExtraInfo[best_player].has_c4 )
					DrawUtils::DrawHudString( ATTRIB_POS_START(), textY, ATTRIB_POS_END(), "Bomb", r, g, b );
				else if( g_PlayerExtraInfo[best_player].vip )
					DrawUtils::DrawHudString( ATTRIB_POS_START(), textY, ATTRIB_POS_END(), "VIP",  r, g, b );
			}
		}
		else
		{
			DrawUtils::DrawHudString( ATTRIB_POS_START(), textY, ATTRIB_POS_END(), gEngfuncs.PlayerInfo_ValueForKey( best_player, "cscl_ver" ),  r, g, b );
		}

		if ( g_PlayerExtraInfo[best_player].sb_health >= 0 && !isDead )
		{
			if ( gHUD.m_pShowHealth->value )
			{
				static char buf[64];
				sprintf( buf, "%d", g_PlayerExtraInfo[best_player].sb_health );
				DrawUtils::DrawHudStringReverse( HP_POS_END(), textY, HP_POS_START(), buf, r, g, b );
			}
		}

		if ( g_PlayerExtraInfo[best_player].sb_account >= 0 )
		{
			if ( gHUD.m_pShowMoney->value )
			{
				static char buf[64];
				sprintf( buf, "$%d", g_PlayerExtraInfo[best_player].sb_account );
				DrawUtils::DrawHudString( MONEY_POS_START(), textY, MONEY_POS_END(), buf, r, g, b );
			}
		}

		// draw kills (right to left)
		if( team && stricmp( team, "SPECTATOR" ) )
		{
			DrawUtils::DrawHudNumberString( KILLS_POS_END(), textY, KILLS_POS_START(), g_PlayerExtraInfo[best_player].frags, r, g, b );

			// draw deaths
			DrawUtils::DrawHudNumberString( DEATHS_POS_END(), textY, DEATHS_POS_START(), g_PlayerExtraInfo[best_player].deaths, r, g, b );
		}

		// draw ping & packetloss
		const char *value;
		if( pl_info->ping <= 5  // must be 0, until Xash's bug not fixed
			&& ( value = gEngfuncs.PlayerInfo_ValueForKey( best_player, "*bot" ) )
			&& atoi( value ) > 0 )
		{
			DrawUtils::DrawHudStringReverse( PING_POS_END(), textY, PING_POS_START(), "BOT", r, g, b );
		}
		else
		{
			static char buf[64];
			sprintf( buf, "%d", pl_info->ping );
			DrawUtils::DrawHudStringReverse( PING_POS_END(), textY, PING_POS_START(), buf, r, g, b );
		}
	
		pl_info->name = NULL;  // set the name to be NULL, so this client won't get drawn again
		ypos += rowHeight;
	}

	return ypos;
}


void CHudScoreboard :: GetAllPlayersInfo( void )
{
	for ( int i = 1; i < MAX_PLAYERS; i++ )
	{
		GetPlayerInfo( i, &g_PlayerInfoList[i] );

		if ( g_PlayerInfoList[i].thisplayer )
			m_iPlayerNum = i;  // !!!HACK: this should be initialized elsewhere... maybe gotten from the engine
	}
}

int CHudScoreboard :: MsgFunc_ScoreInfo( const char *pszName, int iSize, void *pbuf )
{
	BufferReader reader( pszName, pbuf, iSize );
	short cl = reader.ReadByte();
	short frags = reader.ReadShort();
	short deaths = reader.ReadShort();
	short playerclass = reader.ReadShort();
	short teamnumber = reader.ReadShort();
	if ( reader.Bad() || cl <= 0 || cl > MAX_PLAYERS )
		return 0;

	m_iFlags |= HUD_DRAW;
	g_PlayerExtraInfo[cl].frags = frags;
	g_PlayerExtraInfo[cl].deaths = deaths;
	g_PlayerExtraInfo[cl].playerclass = playerclass;
	g_PlayerExtraInfo[cl].teamnumber = teamnumber;

	return 1;
}

// Message handler for TeamInfo message
// accepts two values:
//		byte: client number
//		string: client team name
int CHudScoreboard :: MsgFunc_TeamInfo( const char *pszName, int iSize, void *pbuf )
{
	BufferReader reader( pszName, pbuf, iSize );
	short cl = reader.ReadByte();
	const char *name = reader.ReadString();
	if ( reader.Bad() || cl <= 0 || cl > MAX_PLAYERS )
		return 0;
	int teamNumber = TEAM_UNASSIGNED;
	if( !strcmp( name, "TERRORIST" ) )
		teamNumber = TEAM_TERRORIST;
	else if( !strcmp( name, "CT" ) )
		teamNumber = TEAM_CT;
	else if( !strcmp( name, "SPECTATOR" ) || !strcmp( name, "UNASSIGNED" ) )
	{
		teamNumber = TEAM_SPECTATOR;
		name = "SPECTATOR";
	}

	strncpy( g_PlayerExtraInfo[cl].teamname, name, MAX_TEAM_NAME - 1 );
	g_PlayerExtraInfo[cl].teamname[MAX_TEAM_NAME - 1] = '\0';
	g_PlayerExtraInfo[cl].teamnumber = teamNumber;

	// rebuild the list of teams

	// clear out player counts from teams
	for ( int i = 1; i <= m_iNumTeams; i++ )
	{
		g_TeamInfo[i].players = 0;
	}

	// rebuild the team list
	GetAllPlayersInfo();
	m_iNumTeams = 0;

	for ( int i = 1; i < MAX_PLAYERS; i++ )
	{
		int j;
		//if ( g_PlayerInfoList[i].name == NULL )
		//	continue;

		if ( g_PlayerExtraInfo[i].teamname[0] == 0 )
			continue; // skip over players who are not in a team

		// is this player in an existing team?
		for ( j = 1; j <= m_iNumTeams; j++ )
		{
			if ( g_TeamInfo[j].name[0] == '\0' )
				break;

			if ( !stricmp( g_PlayerExtraInfo[i].teamname, g_TeamInfo[j].name ) )
				break;
		}

		if ( j > m_iNumTeams )
		{
			// they aren't in a listed team, so make a new one
			for ( j = 1; j <= m_iNumTeams; j++ )
			{
				if ( g_TeamInfo[j].name[0] == '\0' )
					break;
			}


			m_iNumTeams = max( j, m_iNumTeams );

			strncpy( g_TeamInfo[j].name, g_PlayerExtraInfo[i].teamname, MAX_TEAM_NAME );
			g_TeamInfo[j].teamnumber = g_PlayerExtraInfo[i].teamnumber;
			g_TeamInfo[j].players = 0;
		}

		g_TeamInfo[j].players++;
	}

	// clear out any empty teams
	for ( int i = 1; i <= m_iNumTeams; i++ )
	{
		if ( g_TeamInfo[i].players < 1 )
			memset( &g_TeamInfo[i], 0, sizeof(team_info_t) );
	}

	return 1;
}

// Message handler for TeamScore message
// accepts three values:
//		string: team name
//		short: teams kills
//		short: teams deaths 
// if this message is never received, then scores will simply be the combined totals of the players.
int CHudScoreboard :: MsgFunc_TeamScore( const char *pszName, int iSize, void *pbuf )
{
	BufferReader reader( pszName, pbuf, iSize );
	const char *teamName = reader.ReadString();
	const int score = reader.ReadShort();
	if ( reader.Bad() || !teamName[0] )
		return 0;

	for ( int i = 1; i <= m_iNumTeams; ++i )
	{
		if ( !stricmp( teamName, g_TeamInfo[i].name ) )
		{
			g_TeamInfo[i].scores_overriden = TRUE;
			g_TeamInfo[i].frags = score;
			break;
		}
	}
	
	return 1;
}

void CHudScoreboard :: DeathMsg( int killer, int victim )
{
	if (victim > 0 && victim <= MAX_PLAYERS)
		g_PlayerExtraInfo[victim].dead = true;

	// if we were the one killed,  or the world killed us, set the scoreboard to indicate suicide
	if ( victim == m_iPlayerNum || killer == 0 )
	{
		m_iLastKilledBy = killer ? killer : m_iPlayerNum;
		m_fLastKillTime = gHUD.m_flTime + 10;	// display who we were killed by for 10 seconds

		if ( killer == m_iPlayerNum )
			m_iLastKilledBy = m_iPlayerNum;
	}
}



void CHudScoreboard :: UserCmd_ShowScores( void )
{
	if( !m_bShowscoresHeld )
		m_flShowscoresStart = gHUD.m_flTime;
	m_bForceDraw = false;
	m_bShowscoresHeld = true;
}

void CHudScoreboard :: UserCmd_HideScores( void )
{
	m_bForceDraw = m_bShowscoresHeld = false;
	LeavePlayerMenuMode();
}


void CHudScoreboard	:: UserCmd_ShowScoreboard2()
{
	LeavePlayerMenuMode();
	if( gEngfuncs.Cmd_Argc() != 9 )
	{
		ConsolePrint("showscoreboard2 <xstart> <xend> <ystart> <yend> <r> <g> <b> <a>");
	}

	xstart     = atof(gEngfuncs.Cmd_Argv(1)) * ScreenWidth;
	xend       = atof(gEngfuncs.Cmd_Argv(2)) * ScreenWidth;
	ystart     = atof(gEngfuncs.Cmd_Argv(3)) * ScreenHeight;
	yend       = atof(gEngfuncs.Cmd_Argv(4)) * ScreenHeight;
	m_colors.r = atoi(gEngfuncs.Cmd_Argv(5));
	m_colors.b = atoi(gEngfuncs.Cmd_Argv(6));
	m_colors.b = atoi(gEngfuncs.Cmd_Argv(7));
	m_colors.a = atoi(gEngfuncs.Cmd_Argv(8));
	m_bDrawStroke = false;
	m_bForceDraw = true;
}

void CHudScoreboard :: UserCmd_HideScoreboard2()
{
	UserCmd_HideScores();
}
