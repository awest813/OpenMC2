//---------------------------------------------------------------------------
// 
// MechCommander 2
//
// TGA file Specifics
//
//---------------------------------------------------------------------------//
// Copyright (C) Microsoft Corporation. All rights reserved.                 //
//===========================================================================//

#ifndef TGAINFO_H
#include"tgainfo.h"
#endif

#include"estring.h"

#include<string.h>
#include<gameos.hpp>
//---------------------------------------------------------------------------
typedef struct _RGB
{
	unsigned char r;
	unsigned char g;
	unsigned char b;
} RGB;

//---------------------------------------------------------------------------
// Always writes 4 bytes per pixel. Where the data ends too early the rest is left as it is
static void copyPixels (MemoryPtr &dest, MemoryPtr source, long pixelSize, long count, bool repeat)
{
	for (long i=0;i<count;i++)
	{
		dest[0] = source[0];
		dest[1] = source[1];
		dest[2] = source[2];

		//---------------------
		// Without alpha data, assume a color key.
		// r 0xff, g 0x00, b 0xff is alpha 0 (Hot Pink)
		// all else is alpha 0xff
		if (pixelSize == 4)
			dest[3] = source[3];
		else
			dest[3] = ((source[2] == 0xff) && (source[1] == 0x0) && (source[0] == 0xff)) ? 0x0 : 0xff;

		dest += 4;
		if (!repeat)
			source += pixelSize;
	}
}

//---------------------------------------------------------------------------
void tgaDecomp(MemoryPtr dest, MemoryPtr source, size_t sourceSize, const TGAFileHeader *tga_header)
{
	//---------------------------------------------------------------------
	// Display Image based on Format 10 (0x0a).  RLE true color.
	const long pixelSize = tga_header->pixel_depth >> 3;
	long pixelsLeft = (long)tga_header->width * tga_header->height;

	//----------------------------------------------------------------
	// Some programs let a packet go on in the next row, so don't look
	// at the rows here.
	while ((pixelsLeft > 0) && (sourceSize > 0))
	{
		//----------------------------------------------------------
		// Only an RLE packet if MSbit is 1
		const bool repeat = (*source & 0x80) != 0;
		long count = (*source & 0x7f) + 1;
		source++;
		sourceSize--;

		if (count > pixelsLeft)
			count = pixelsLeft;

		size_t used = repeat ? pixelSize : count * pixelSize;
		if (used > sourceSize)
		{
			if (repeat)
				return;
			count = (long)(sourceSize / pixelSize);
			used = count * pixelSize;
			sourceSize = used;
		}

		copyPixels(dest,source,pixelSize,count,repeat);
		source += used;
		sourceSize -= used;
		pixelsLeft -= count;
	}
}

//---------------------------------------------------------------------------
void flipTopToBottom (MemoryPtr buffer, BYTE depth, long width, long height)
{
	//-----------------------------------------------------------
	// ScanLine by Scanline
	MemoryPtr tmpBuffer = (MemoryPtr)malloc(width * height * (depth>>3));
	MemoryPtr tmpPointer = tmpBuffer;

	//----------------------------------
	// Point to last scanline.
	long pixelWidth = width * (depth >> 3);
	MemoryPtr workBuffer = buffer + ((height - 1) * pixelWidth);
	
	for (long i=0;i<height;i++)
	{
		memcpy(tmpBuffer,workBuffer,pixelWidth);

		workBuffer -= pixelWidth;
		tmpBuffer += pixelWidth;
	}

	memcpy(buffer,tmpPointer,width * height * (depth>>3));

	free(tmpPointer);
}
	
//---------------------------------------------------------------------------
void tgaCopy (MemoryPtr dest, MemoryPtr src, long size)
{
	long numCopied = 0;
	while (numCopied != size)
	{
		*dest = *src;
		dest++;
		src++;

		*dest = *src;
		dest++;
		src++;

		*dest = *src;
		dest++;
		src++;

		*dest = 0xff;
		dest++;
		numCopied++;
	}
}

// The pixels of a file, or NULL if it is not one of this size with all its pixels
MemoryPtr findImage (MemoryPtr buffer, size_t bufferSize, long width, long height, size_t &imageSize)
{
	const TGAFileHeader *header = (const TGAFileHeader *)buffer;
	if (!buffer || (bufferSize < sizeof(TGAFileHeader)) || (width < 0) || (height < 0) ||
		(header->width != width) || (header->height != height))
		return NULL;

	size_t start = sizeof(TGAFileHeader) + header->image_id_len;
	if (header->color_map)
		start += (size_t)(unsigned short)header->cm_length * (header->cm_entry_size>>3);
	if (bufferSize < start)
		return NULL;
	imageSize = bufferSize - start;

	const long depth = header->pixel_depth;
	switch (header->image_type)
	{
		case UNC_TRUE:
		case RLE_TRUE:
			if ((depth != 24) && (depth != 32))
				return NULL;
			break;

		case UNC_PAL:
		case UNC_GRAY:
			if (depth != 8)
				return NULL;
			break;
	}
	if ((header->image_type <= UNC_GRAY) && (imageSize / ((depth>>3) ? (depth>>3) : 1) < (size_t)width * height))
		return NULL;

	return buffer + start;
}

//---------------------------------------------------------------------------
static const int g_textureCache_BufferSize = 16384/*64*64*sizeof(DWORD)*/;
static BYTE g_textureCache_Buffer[g_textureCache_BufferSize];
EString *g_textureCache_FilenameOfLastLoadedTexture = NULL;/*This is an (EString *) instead of an EString because apparently gos memory management has a problem with global static allocation of EStrings.*/
static int g_textureCache_WidthOfLastLoadedTexture = 0;/*just to be sure*/
static int g_textureCache_HeightOfLastLoadedTexture = 0;/*just to be sure*/
static int g_textureCache_NumberOfConsecutiveLoads = 0;
static bool g_textureCache_LastTextureIsCached = false;

void loadTGATexture (FilePtr tgaFile, MemoryPtr ourRAM, long width, long height)
{
	if (!g_textureCache_FilenameOfLastLoadedTexture)
		g_textureCache_FilenameOfLastLoadedTexture = new EString;

	if (width * height * sizeof(DWORD) <= g_textureCache_BufferSize)
	{
		if ((g_textureCache_FilenameOfLastLoadedTexture->Data())
			&& (0 == strcmp(tgaFile->getFilename(), g_textureCache_FilenameOfLastLoadedTexture->Data()))
			&& ((const int)width == g_textureCache_WidthOfLastLoadedTexture)
			&& ((const int)height == g_textureCache_HeightOfLastLoadedTexture)
			)
		{
			if (g_textureCache_LastTextureIsCached)
			{
				g_textureCache_NumberOfConsecutiveLoads += 1;
				memcpy(ourRAM, g_textureCache_Buffer, width*height*sizeof(DWORD));
				return;
			}
		}
	}

	MemoryPtr tgaBuffer = (MemoryPtr)malloc(tgaFile->fileSize());

	tgaFile->read(tgaBuffer,tgaFile->fileSize());

	//---------------------------------------
	// Parse out TGAHeader.
	TGAFileHeader *header = (TGAFileHeader *)tgaBuffer;
	size_t imageSize = 0;
	MemoryPtr image = findImage(tgaBuffer,tgaFile->fileSize(),width,height,imageSize);
	if (!image)
	{
		SPEW(("TGA","%s is damaged or not %ld x %ld\n",tgaFile->getFilename(),width,height));
		memset(ourRAM,0,width * height * sizeof(DWORD));
		free(tgaBuffer);
		return;
	}

	switch (header->image_type)
	{
		case UNC_PAL:
		{
			//------------------------------------------------
			// If palette, use entries to create 24Bit image.
		}
		break;

		case UNC_TRUE:
		{
			//------------------------------------------------
			// This is just a bitmap.  Copy it into ourRAM.
			if (header->pixel_depth == 32)
				memcpy(ourRAM,image,width * height * 4);
			else
				tgaCopy(ourRAM,image,width * height);

			//------------------------------------------------------------------------
			// Must check image_descriptor to see if we need to un upside down image.
			bool left = (header->image_descriptor & 16) != 0;
			bool top = (header->image_descriptor & 32) != 0;

			if (!top && !left)
			{
				//--------------------------------
				// Image is Upside down.
				flipTopToBottom(ourRAM,32,width,height);
			}
			else if (!top && left)
			{
				//flipTopToBottom(ourRAM,header->pixel_depth,width,height);
				//flipRightToLeft(ourRAM,header->pixel_depth,width,height);
			}
			else if (top && left)
			{
				//flipRightToLeft(ourRAM,header->pixel_depth,width,height);
			}
		}
		break;

		case RLE_PAL:
		{
			//------------------------------------------------
			// If palette, use entries to create 24Bit image.
		}
		break;

		case RLE_TRUE:
		{
			memset(ourRAM,0,width * height * sizeof(DWORD));
			tgaDecomp(ourRAM,image,imageSize,header);

			//------------------------------------------------------------------------
			// Must check image_descriptor to see if we need to un upside down image.
			bool left = (header->image_descriptor & 16) != 0;
			bool top = (header->image_descriptor & 32) != 0;

			if (!top && !left)
			{
				//--------------------------------
				// Image is Upside down.
				flipTopToBottom(ourRAM,32,width,height);
			}
			else if (!top && left)
			{
				//flipTopToBottom(ourRAM,header->pixel_depth,width,height);
				//flipRightToLeft(ourRAM,header->pixel_depth,width,height);
			}
			else if (top && left)
			{
				//flipRightToLeft(ourRAM,header->pixel_depth,width,height);
			}
		}
		break;
	}

	free(tgaBuffer);

	if (width * height * sizeof(DWORD) <= g_textureCache_BufferSize)
	{
		if ((g_textureCache_FilenameOfLastLoadedTexture->Data())
			&& (0 == strcmp(tgaFile->getFilename(), g_textureCache_FilenameOfLastLoadedTexture->Data()))
			&& ((const int)width == g_textureCache_WidthOfLastLoadedTexture)
			&& ((const int)height == g_textureCache_HeightOfLastLoadedTexture)
			)
		{
			g_textureCache_NumberOfConsecutiveLoads += 1;
			if (2 == g_textureCache_NumberOfConsecutiveLoads )
			{
				memcpy(g_textureCache_Buffer, ourRAM, width*height*sizeof(DWORD));
				(*g_textureCache_FilenameOfLastLoadedTexture) = tgaFile->getFilename();
				g_textureCache_WidthOfLastLoadedTexture = width;
				g_textureCache_HeightOfLastLoadedTexture = height;
				g_textureCache_LastTextureIsCached = true;
			}
		}
		else
		{
			(*g_textureCache_FilenameOfLastLoadedTexture) = tgaFile->getFilename();
			g_textureCache_WidthOfLastLoadedTexture = width;
			g_textureCache_HeightOfLastLoadedTexture = height;
			g_textureCache_NumberOfConsecutiveLoads = 1;
			g_textureCache_LastTextureIsCached = false;
		}
	}
}	

void loadTGAMask (FilePtr tgaFile, MemoryPtr ourRAM, long width, long height)
{
	MemoryPtr tgaBuffer = (MemoryPtr)malloc(tgaFile->fileSize());

	tgaFile->read(tgaBuffer,tgaFile->fileSize());

	//---------------------------------------
	// Parse out TGAHeader.
	TGAFileHeader *header = (TGAFileHeader *)tgaBuffer;
	size_t imageSize = 0;
	MemoryPtr image = findImage(tgaBuffer,tgaFile->fileSize(),width,height,imageSize);
	if (!image)
	{
		SPEW(("TGA","%s is damaged or not %ld x %ld\n",tgaFile->getFilename(),width,height));
		memset(ourRAM,0,width * height);
		free(tgaBuffer);
		return;
	}
	gosASSERT(header->image_type != UNC_TRUE);
	gosASSERT(header->image_type != RLE_TRUE);
	gosASSERT(header->image_type != RLE_PAL);

	switch (header->image_type)
	{
		case UNC_PAL:
		case UNC_GRAY:
		{
			//------------------------------------------------
			// This is just a bitmap.  Copy it into ourRAM.
			memcpy(ourRAM,image,width * height);

			//------------------------------------------------------------------------
			// Must check image_descriptor to see if we need to un upside down image.
			bool left = (header->image_descriptor & 16) != 0;
			bool top = (header->image_descriptor & 32) != 0;

			if (!top && !left)
			{
				//--------------------------------
				// Image is Upside down.
				flipTopToBottom(ourRAM,header->pixel_depth,width,height);
			}
			else if (!top && left)
			{
				flipTopToBottom(ourRAM,header->pixel_depth,width,height);
				//flipRightToLeft(ourRAM,header->pixel_depth,width,height);
			}
			else if (top && left)
			{
				//flipRightToLeft(ourRAM,header->pixel_depth,width,height);
			}
		}
		break;

		case RLE_PAL:
		{
		}
		break;
	}

	free(tgaBuffer);
}	

//---------------------------------------------------------------------------
