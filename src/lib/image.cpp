#include "image.h"

// The stb implementations for the library, the application and the tests
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

namespace mt::io {

	bool decodeImage(const byte *data, size_t length, Image &image)
	{
		int comp = 0;
		byte *pixels = stbi_load_from_memory(data, int(length), &image.width, &image.height, &comp, STBI_rgb_alpha);
		if (!pixels)
		{
			return false;
		}
		image.pixels.assign(pixels, pixels + size_t(image.width) * size_t(image.height) * 4);
		stbi_image_free(pixels);
		return true;
	}

	namespace {
		bool validImage(const Image &image)
		{
			return image.width > 0 && image.height > 0 && image.pixels.size() >= size_t(image.width) * size_t(image.height) * 4;
		}

		void append(void *context, void *data, int size)
		{
			auto *target = static_cast<std::vector<byte> *>(context);
			target->insert(target->end(), static_cast<byte *>(data), static_cast<byte *>(data) + size);
		}

		/*! The pixels without their alpha */
		std::vector<byte> rgb(const Image &image)
		{
			std::vector<byte> out;
			out.reserve(size_t(image.width) * size_t(image.height) * 3);
			for (size_t p = 0; p + 3 < image.pixels.size(); p += 4)
			{
				out.insert(out.end(), {image.pixels[p], image.pixels[p + 1], image.pixels[p + 2]});
			}
			return out;
		}
	}

	std::vector<byte> encodePNG(const Image &image)
	{
		std::vector<byte> out;
		if (!validImage(image))
		{
			return out;
		}
		stbi_write_png_to_func(append, &out, image.width, image.height, 4, image.pixels.data(), image.width * 4);
		return out;
	}

	bool hasAlpha(const Image &image)
	{
		for (size_t p = 3; p < image.pixels.size(); p += 4)
		{
			if (image.pixels[p] != 255)
			{
				return true;
			}
		}
		return false;
	}

	std::vector<byte> encodeTGA(const Image &image)
	{
		std::vector<byte> out;
		if (!validImage(image))
		{
			return out;
		}
		// stb writes RLE by default (stbi_write_tga_with_rle)
		if (hasAlpha(image))
		{
			stbi_write_tga_to_func(append, &out, image.width, image.height, 4, image.pixels.data());
		}
		else
		{
			const auto pixels = rgb(image);
			stbi_write_tga_to_func(append, &out, image.width, image.height, 3, pixels.data());
		}
		return out;
	}

	std::vector<byte> encodeJPG(const Image &image, int quality)
	{
		std::vector<byte> out;
		if (!validImage(image))
		{
			return out;
		}
		const auto pixels = rgb(image);
		stbi_write_jpg_to_func(append, &out, image.width, image.height, 3, pixels.data(), std::clamp(quality, 1, 100));
		return out;
	}

	std::string imageMimeType(const byte *data, size_t length)
	{
		static const byte png[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
		if (length >= 8 && std::equal(png, png + 8, data))
		{
			return "image/png";
		}
		if (length >= 3 && data[0] == 0xff && data[1] == 0xd8 && data[2] == 0xff)
		{
			return "image/jpeg";
		}
		return "";
	}
}
