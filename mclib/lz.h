//---------------------------------------------------------------------------
//
// LZ Compress/Decompress Headers
//
//---------------------------------------------------------------------------//
// Copyright (C) Microsoft Corporation. All rights reserved.                 //
//===========================================================================//

#ifndef LZ_H
#define LZ_H

#include <stddef.h> // size_t

//---------------------------------------------------------------------------
typedef unsigned char* MemoryPtr;
// returns 0 on errors, also when the data does not fit into destSize bytes
size_t LZDecomp (MemoryPtr dest, MemoryPtr src, size_t srcLen, size_t destSize = (size_t)-1);
size_t LZCompress (MemoryPtr dest,  MemoryPtr src, size_t len);

//---------------------------------------------------------------------------
#endif
