#include "utils/Image.h"

#include <stdio.h>
#include <cstring>
#include <stdlib.h>
#include <algorithm>
#include <cassert>
#include <vector>

//#include "math/vec.h"
//#include "system/types.h"
//#include "system/defines.h"


#ifdef _WIN32
#pragma warning(disable : 4996)
#else
#define stricmp strcasecmp
#endif


void Image::clear(){
	delete[] pixels;
	pixels = NULL;
	width = height = 0;
	format = FORMAT_NONE;
}

// Pack header tightly
#pragma pack (push, 1)

struct TGAHeader {
	unsigned char  descLen;
	unsigned char  cmapType;
	unsigned char  imageType;
	unsigned short cmapStart;
	unsigned short cmapEntries;
	unsigned char  cmapBits;
	unsigned short xOffset;
	unsigned short yOffset;
	unsigned short width;
	unsigned short height;
	unsigned char  bpp;
	unsigned char  attrib;
};

struct BMPHeader {
	unsigned short bfType;
	unsigned int   bfSize;
	unsigned short bfReserved1;
	unsigned short bfReserved2;
	unsigned int   bfOffBits;
	unsigned int   biSize;
	unsigned int   biWidth;
	unsigned int   biHeight;
	unsigned short biPlanes;
	unsigned short biBitCount;
	unsigned int   biCompression;
	unsigned int   biSizeImage;
	unsigned int   biXPelsPerMeter;
	unsigned int   biYPelsPerMeter;
	unsigned int   biClrUsed;
	unsigned int   biClrImportant;
};
#pragma pack(pop)

enum class TGADataType {
	kNoImageData = 0,
	kUncompressedColorMapped = 1,
	kUncompressedRGB = 2,
	kUncompressedBlackAndWhite = 3,
	kRLEColorMapped = 9,
	kRLERGB = 10,
	kCompressedBlackAndWhite = 11,
	kCompressedColorMappedHuffman = 32,
	kCompressedColorMappedHuffman4PassQuadTree = 33,
};

template <typename DATA_TYPE>
inline void swapChannels(DATA_TYPE *pixels, int nPixels, const int channels, const int ch0, const int ch1){
	do {
		DATA_TYPE tmp = pixels[ch1];
		pixels[ch1] = pixels[ch0];
		pixels[ch0] = tmp;
		pixels += channels;
	} while (--nPixels);
}


static FORMAT getFormatFromBpp(const unsigned int bpp) {
	switch (bpp) {
	case 8:
		return FORMAT_I8;
		break;
	case 16:
		return FORMAT_RGBA8;
		break;
	case 24:
		return FORMAT_RGB8;
		break;
	case 32:
		return FORMAT_RGBA8;
		break;
    default:
        assert(0 && "bad bpp");
        return FORMAT_RGBA8;
	}
}

Image::Image(void)
{
	pixels = 0;
	width = height = 0;
	format = FORMAT_NONE;
}

Image::~Image(void)
{
	delete[] pixels;
}

unsigned char *Image::create(const FORMAT fmt, const int w, const int h){
	format = fmt;
	width  = w;
	height = h;

	const size_t size = (size_t)w * h * getBytesPerPixel(fmt);
	delete[] pixels;
	pixels = new unsigned char[size];

	return pixels;
}

bool Image::loadFromFile(const char *fileName){
	const char *ext = strrchr(fileName, '.');
	if (ext == NULL) return false;

	ext++;
	if (stricmp(ext, "tga") == 0)
	{
		return loadTGA(fileName);
	}
	else if (stricmp(ext, "bmp") == 0)
	{
		return loadBMP(fileName);
	}
	return false;
} 

// Packets of either one pixel to repeat or some to copy, 128 at most. One may go on in the next row
static bool decompressTGA(const unsigned char* src, size_t len, size_t pixelSize, size_t numPixels, std::vector<unsigned char>& out)
{
	if (len / (pixelSize + 1) * 128 < numPixels)
		return false; // too little for this size in any case

	const size_t size = numPixels * pixelSize;
	out.reserve(size);
	while (out.size() < size) {
		if (len < pixelSize + 1)
			return false;
		const bool repeat = (*src & 0x80) != 0;
		size_t count = (*src & 0x7f) + 1;
		count = std::min(count, (size - out.size()) / pixelSize);
		src++;
		len--;

		const size_t used = repeat ? pixelSize : count * pixelSize;
		if (len < used)
			return false;
		for (size_t i = 0; i < (repeat ? count : 1); i++)
			out.insert(out.end(), src, src + used);
		src += used;
		len -= used;
	}
	return true;
}

bool Image::loadTGA(const char *fileName){
	clear();

	FILE *file;

	if ((file = fopen(fileName, "rb")) == NULL) return false;
	return loadTGA(file);
}

bool Image::loadTGA(FILE* file)
{
	std::vector<unsigned char> data;
	if (fseek(file, 0, SEEK_END) == 0 && ftell(file) > 0) {
		data.resize(ftell(file));
		rewind(file);
		data.resize(fread(data.data(), 1, data.size(), file));
	}
	fclose(file);
	return loadTGA(data.data(), data.size());
}

bool Image::loadTGA(const unsigned char* mem, size_t len)
{
	clear();

	TGAHeader header;
	if (!mem || len < sizeof(header))
		return false;

	memcpy(&header, mem, sizeof(header));

	// The description and the palette, which is of no use for true colour, come before the pixels
	const size_t start = sizeof(header) + header.descLen +
		(header.cmapType ? (size_t)header.cmapEntries * ((header.cmapBits + 7) / 8) : 0);
	if (len < start)
		return false;
	mem += start;
	len -= start;

	if (header.bpp != 8 && header.bpp != 16 && header.bpp != 24 && header.bpp != 32)
		return false;
	if (header.width == 0 || header.height == 0)
		return false;

	const size_t pixelSize = header.bpp / 8;
	const size_t numPixels = (size_t)header.width * header.height;

	if (header.imageType == (unsigned char)TGADataType::kUncompressedRGB) {
		if (len / pixelSize < numPixels)
			return false;
		return loadTGA(&header, mem);
	}
	else if (header.imageType == (unsigned char)TGADataType::kRLERGB) {
		std::vector<unsigned char> raw;
		return decompressTGA(mem, len, pixelSize, numPixels, raw) && loadTGA(&header, raw.data());
	}

	return false;
}

bool Image::loadTGA(const TGAHeader* header, const unsigned char* readPixels)
{
	width  = header->width;
	height = header->height;

	format = getFormatFromBpp(header->bpp);

	int pixelSize = header->bpp / 8;

	unsigned char *dest;
	const unsigned char *src = readPixels + (size_t)width * (height - 1) * pixelSize;

	int x, y;
	switch (header->bpp) {
		case 8:
			dest = pixels = new unsigned char[width * height];
			for (y = 0; y < height; y++){
				memcpy(dest, src, width);
				dest += width;
				src -= width;
			}
			break;
		case 16:
			dest = pixels = new unsigned char[width * height * 4];
			for (y = 0; y < height; y++){
				for (x = 0; x < width; x++){
					const unsigned short tempPixel = (unsigned short)(src[0] | src[1] << 8);

					dest[0] = ((tempPixel >> 10) & 0x1F) << 3;
					dest[1] = ((tempPixel >>  5) & 0x1F) << 3;
					dest[2] = ((tempPixel      ) & 0x1F) << 3;
					dest[3] = ((tempPixel >> 15) ? 0xFF : 0);
					dest += 4;
					src += 2;
				}
				src -= 4 * width;
			}
			break;
		case 24:
			dest = pixels = new unsigned char[width * height * 3];
			for (y = 0; y < height; y++){
				for (x = 0; x < width; x++){
					*dest++ = src[2];
					*dest++ = src[1];
					*dest++ = src[0];
					src += 3;
				}
				src -= 6 * width;
			}
			break;
		case 32:
			dest = pixels = new unsigned char[width * height * 4];
			for (y = 0; y < height; y++){
				for (x = 0; x < width; x++){
					*dest++ = src[2];
					*dest++ = src[1];
					*dest++ = src[0];
					*dest++ = src[3];
					src += 4;
				}
				src -= 8 * width;
			}
			break;
	}

	if (header->attrib & 0x20) flip();

	return true;
}


bool Image::loadBMP(const char *fileName){
	clear();

	FILE *file = fopen(fileName, "rb");
	if (file == NULL) return false;

	return loadBMP(file);
}

bool Image::loadBMP(FILE* file)
{
	// Read the header
	BMPHeader header;
	if (fread(&header, sizeof(header), 1, file) != 1 || header.bfType != 0x4D42){
		fclose(file);
		return false;
	}

    // seek to start of image data
    fseek(file, header.bfOffBits, SEEK_SET);

	// Not from the top down (negative height), and only what the file can hold, which has a palette or 3 bytes per pixel
	const long dataStart = ftell(file);
	fseek(file, 0, SEEK_END);
	const long fileLength = ftell(file);
	fseek(file, dataStart, SEEK_SET);
	if (header.biWidth == 0 || header.biHeight == 0 || header.biWidth > 32768 || header.biHeight > 32768 ||
		dataStart < 0 || (long long)header.biWidth * header.biHeight > (long long)fileLength - dataStart) {
		fclose(file);
		return false;
	}

	width    = header.biWidth;
	height   = header.biHeight;

	switch (header.biBitCount){
		case 8:
			// No support for RLE compressed bitmaps
			if (header.biCompression){
				fclose(file);
				return false;
			}
			format = FORMAT_RGB8;
			pixels = new unsigned char[width * height * 3];

			// it comes before the pixels
			unsigned char palette[1024];
			memset(palette, 0, sizeof(palette));
			fseek(file, 14 + header.biSize, SEEK_SET);
			fread(palette, 1, std::min(sizeof(palette), (size_t)header.biClrUsed ? (size_t)header.biClrUsed * 4 : sizeof(palette)), file);
			fseek(file, dataStart, SEEK_SET);

			// 8-bit paletted bitmap
			unsigned char *tmp;
			tmp = new unsigned char[width]();
			for (int i = height - 1; i >= 0; i--){
				unsigned char *dest = pixels + i * width * 3;
				fread(tmp, width, 1, file);
				fseek(file, (4 - width % 4) % 4, SEEK_CUR); // rows are filled up to 4 bytes
				int len = width;
				do {
					unsigned char *src = palette + ((*tmp++) << 2);
					*dest++ = src[2];
					*dest++ = src[1];
					*dest++ = src[0];
				} while (--len);
				tmp -= width;
			}
			delete[] tmp;
			break;
		case 24:
		case 32:
			int nChannels;
			if (header.biBitCount == 24){
				nChannels = 3;
				format = FORMAT_RGB8;
			} else {
				nChannels = 4;
				format = FORMAT_RGBA8;
			}
			pixels = new unsigned char[width * height * nChannels]();
			for (int i = height - 1; i >= 0; i--){
				unsigned char *dest = pixels + i * width * nChannels;
				fread(dest, width * nChannels, 1, file);
				fseek(file, (4 - width * nChannels % 4) % 4, SEEK_CUR);
				swapChannels(dest, width, nChannels, 0, 2);
			}
			break;
		default:
			fclose(file);
			return false;
	}

	fclose(file);

	return true;
}


bool Image::flip(){

	int lineWidth = getBytesPerPixel(format) * width;
	unsigned char *newPixels = new unsigned char[lineWidth * height];

	for (int i = 0; i < height; i++){
		memcpy(newPixels + i * lineWidth, pixels + (height - 1 - i) * lineWidth, lineWidth);
	}

	delete[] pixels;
	pixels = newPixels;

	return true;
}
