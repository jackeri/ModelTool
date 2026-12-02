#pragma once

#include "library.h"
#include "texture_lookup.h"

namespace mt::io {

	/**
	 * Decode an image file (tga, jpg, png, bmp, ...) into RGBA pixels, the first row is the top of the image
	 * @param data file data
	 * @param length file length
	 * @param image decoded image
	 * @return false if the data is not an image
	 */
	bool decodeImage(const byte *data, size_t length, Image &image);

	/**
	 * Encode RGBA pixels as a PNG file
	 * @param image image to encode
	 * @return PNG file data, empty for an invalid image
	 */
	std::vector<byte> encodePNG(const Image &image);

	/**
	 * Encode RGBA pixels as a TGA file (RLE compressed); without alpha (every pixel opaque) as RGB
	 * @param image image to encode
	 * @return TGA file data, empty for an invalid image
	 */
	std::vector<byte> encodeTGA(const Image &image);

	/**
	 * Encode the RGB of the pixels as a JPEG file (the alpha is dropped)
	 * @param image image to encode
	 * @param quality 1..100
	 * @return JPEG file data, empty for an invalid image
	 */
	std::vector<byte> encodeJPG(const Image &image, int quality = 90);

	/**
	 * @param image image to check
	 * @return true if some pixel is not fully opaque
	 */
	bool hasAlpha(const Image &image);

	/**
	 * @param data file data
	 * @param length file length
	 * @return "image/png" or "image/jpeg" when the data is a PNG or a JPEG file, else empty
	 */
	std::string imageMimeType(const byte *data, size_t length);
}
