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
//  parsemsg.h
//
#pragma once
#define ASSERT( x )

#include <stdint.h>
#include <string.h>

class BufferReader
{
public:
	BufferReader( const char *name, void *buf, int size ) :
		m_szMsgName( name ), m_pBuf( static_cast<const uint8_t *>(buf) ),
		m_iSize( buf && size > 0 ? static_cast<size_t>(size) : 0 ), m_iRead( 0 ),
		m_bBad( size < 0 || (!buf && size > 0) ) {}
	BufferReader( void *buf, int size ) : BufferReader( "not set", buf, size ) {}

#ifdef _DEBUG
	inline ~BufferReader( void );
#endif

	bool Bad( void ) const { return m_bBad; }
	size_t Remaining( void ) const { return m_iSize - m_iRead; }
	bool CanRead( size_t length ) const { return !Bad() && length <= Remaining(); }

	int8_t ReadChar( void );
	uint8_t ReadByte( void );
	int16_t ReadShort( void );
	int16_t ReadWord( void );
	int32_t ReadLong( void ); // no mistake here, we assume that long is 32 bit.
	const char *ReadString( void );
	float ReadFloat( void );
	float ReadCoord( void );
	float ReadAngle( void );
	float ReadHiResAngle( void );
	Vector ReadCoordVector( void );

private:
	template<typename T> T Read( void );
	const char *m_szMsgName;
	const uint8_t *m_pBuf;
	size_t   m_iSize;
	size_t   m_iRead;
	bool     m_bBad;
};

template<typename T>
inline T BufferReader::Read( void )
{
	if( !CanRead( sizeof( T ) ) )
	{
		m_bBad = true;
		return static_cast<T>(-1);
	}

	T t;
	memcpy( &t, m_pBuf + m_iRead, sizeof( T ) );
	m_iRead += sizeof( T );

	return t;
}

inline int8_t BufferReader::ReadChar( void )
{
	return Read<int8_t>();
}

inline uint8_t BufferReader::ReadByte( void )
{
	return Read<uint8_t>();
}

inline int16_t BufferReader::ReadShort( void )
{
	return Read<int16_t>();
}

inline int16_t BufferReader::ReadWord( void )
{
	return ReadShort();
}

inline int32_t BufferReader::ReadLong( void )
{
	return Read<int32_t>();
}

inline const char *BufferReader::ReadString( void )
{
	if( !CanRead( 1 ) )
	{
		m_bBad = true;
		return "";
	}

	const char *start = reinterpret_cast<const char *>(m_pBuf + m_iRead);
	const char *end = static_cast<const char *>(memchr( start, '\0', Remaining() ));
	if( !end )
	{
		m_bBad = true;
		return "";
	}

	m_iRead += end - start + 1;
	return start;
}

inline float BufferReader::ReadFloat( void )
{
	return Read<float>();
}

inline float BufferReader::ReadCoord( void )
{
	return ReadShort() * 0.125f;
}

inline Vector BufferReader::ReadCoordVector( void )
{
	Vector v;
	v.x = ReadCoord();
	v.y = ReadCoord();
	v.z = ReadCoord();

	return v;
}

inline float BufferReader::ReadAngle( void )
{
	return ReadChar() * 360.0f / 256.0f;
}

inline float BufferReader::ReadHiResAngle( void )
{
	return ReadShort() * 360.0f / 65536.0f;
}

#ifdef _DEBUG
BufferReader::~BufferReader()
{
	//if( m_iRead < m_iSize - 1 )
	//	gEngfuncs.Con_DPrintf( "BufferReader(%s): destroyed before reaching end. Expected %i, read %i\n", m_szMsgName, m_iSize, m_iRead );
}
#endif
