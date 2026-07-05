// TextureLoader.cpp
#include "TextureLoader.h"
#include <algorithm>
#include <filesystem>
#include <vector>
#include <chrono>
#include <random>
#include <cmath>
#include <array>
#include <iostream>

// Pentru incarcare imagini (stb_image)
#define STB_IMAGE_IMPLEMENTATION
#define STB_NO_SIMD
#include <stb_image.h>

namespace fs = std::filesystem;

TextureLoader::TextureLoader() = default;
TextureLoader::~TextureLoader() = default;

bool TextureLoader::fileExists(const std::string& path) 
{
    std::error_code ec;
    return fs::exists(path, ec);
}

void TextureLoader::freeTexture(GLuint textureId) 
{
    if (textureId != 0) glDeleteTextures(1, &textureId);
}

void TextureLoader::cleanup() 
{
    // Nu sunt resurse persistente aici
    // Texturile sunt gestionate de VisionSimulator prin freeTexture().
    lastError.clear();
}

static int clampi(int v, int lo, int hi) { return (v < lo) ? lo : (v > hi ? hi : v); }

static bool digitMask5x7(char d, int x, int y) 
{
    static const std::array<std::array<uint8_t, 7>, 10> M = 
    { {
        {{0b01110,0b10001,0b10011,0b10101,0b11001,0b10001,0b01110}}, //0
        {{0b00100,0b01100,0b00100,0b00100,0b00100,0b00100,0b01110}}, //1
        {{0b01110,0b10001,0b00001,0b00010,0b00100,0b01000,0b11111}}, //2
        {{0b01110,0b10001,0b00001,0b00110,0b00001,0b10001,0b01110}}, //3
        {{0b00010,0b00110,0b01010,0b10010,0b11111,0b00010,0b00010}}, //4
        {{0b11111,0b10000,0b11110,0b00001,0b00001,0b10001,0b01110}}, //5
        {{0b00110,0b01000,0b10000,0b11110,0b10001,0b10001,0b01110}}, //6
        {{0b11111,0b00001,0b00010,0b00100,0b01000,0b01000,0b01000}}, //7
        {{0b01110,0b10001,0b10001,0b01110,0b10001,0b10001,0b01110}}, //8
        {{0b01110,0b10001,0b10001,0b01111,0b00001,0b00010,0b01100}}, //9
    } };
    if (d < '0' || d > '9') return false;
    const int idx = d - '0';
    if (x < 0 || x > 4 || y < 0 || y > 6) return false;
    uint8_t row = M[idx][y];
    return ((row >> (4 - x)) & 1) != 0;
}

static void buildNumberMask(
    std::vector<uint8_t>& mask, // 0/1
    int w, int h,
    const std::string& number,
    int thicknessPx
) {
    // Construim o masca per-pixel pentru numar, centrat pe ecran.
    mask.assign((size_t)w * (size_t)h, 0);

    const int digitW = 5;
    const int digitH = 7;

    // Scale moderat ca sa arate ca numar, nu ca bloc.
    const int scale = std::max(20, std::min(w, h) / 40);
    const int spacing = scale * 1.5;

    const int totalW = (int)number.size() * (digitW * scale) + ((int)number.size() - 1) * spacing;
    const int startX = (w - totalW) / 2;
    const int startY = (h - digitH * scale) / 2;

    // 1) Masca "subtire" (fara dilatare)
    for (int py = 0; py < h; py++) {
        for (int px = 0; px < w; px++) {
            int x = px - startX;
            int y = py - startY;

            if (y < 0 || y >= digitH * scale) continue;
            if (x < 0 || x >= totalW) continue;

            const int block = digitW * scale + spacing;
            int di = x / block;
            if (di < 0 || di >= (int)number.size()) continue;

            int inX = x - di * block;
            if (inX >= digitW * scale) continue; // in spacing

            int gx = inX / scale;
            int gy = y / scale;

            if (digitMask5x7(number[di], gx, gy)) {
                mask[(size_t)py * (size_t)w + (size_t)px] = 1;
            }
        }
    }

    // 2) Dilatare usoara in pixeli (ca sa nu fie prea “subtire”)
    if (thicknessPx <= 0) return;

    std::vector<uint8_t> tmp = mask;
    for (int py = 0; py < h; py++) {
        for (int px = 0; px < w; px++) {
            if (tmp[(size_t)py * (size_t)w + (size_t)px] == 0) continue;

            for (int oy = -thicknessPx; oy <= thicknessPx; oy++) {
                for (int ox = -thicknessPx; ox <= thicknessPx; ox++) {
                    int nx = px + ox;
                    int ny = py + oy;
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;

                    // Dilatare circulara (mai naturala)
                    if (ox * ox + oy * oy > thicknessPx * thicknessPx) continue;

                    mask[(size_t)ny * (size_t)w + (size_t)nx] = 1;
                }
            }
        }
    }
}

GLuint TextureLoader::createTestPattern() 
{
    // Pattern tip Ishihara: puncte + numar ascuns (random din lista).
    const int w = 900;
    const int h = 900;

    std::vector<unsigned char> rgb((size_t)w * (size_t)h * 3, 0);

    // Fundal in afara cercului
    for (int y = 0; y < h; y++) 
        for (int x = 0; x < w; x++) 
        {
            size_t idx = ((size_t)y * (size_t)w + (size_t)x) * 3;
            rgb[idx + 0] = 10;
            rgb[idx + 1] = 10;
            rgb[idx + 2] = 10;
        }    

    // Palete: fundal (orange) vs numar (teal/green)
    const std::array<std::array<uint8_t, 3>, 10> palBg = { {
        {{240,178,110}},{{232,165, 98}},{{222,150, 86}},{{210,138, 76}},{{200,125, 70}},
        {{248,190,125}},{{235,170,105}},{{220,155, 92}},{{205,140, 80}},{{190,125, 70}},
    } };
    const std::array<std::array<uint8_t, 3>, 10> palNum = { {
        {{ 40,170,130}},{{ 35,155,118}},{{ 55,185,145}},{{ 30,145,110}},{{ 65,195,155}},
        {{ 38,160,125}},{{ 50,175,140}},{{ 28,138,106}},{{ 70,200,160}},{{ 45,165,130}},
    } };

    // Generator de numere aleatoare (RNG) pentru selectarea numarului
    static const std::array<const char*, 6> numbers = { "12","17","29","45","74","8" };

    std::random_device rd;
    std::seed_seq seq{ rd(), rd(), (unsigned)std::chrono::high_resolution_clock::now().time_since_epoch().count() };
    std::mt19937 rng(seq);

    std::uniform_int_distribution<int> pickNum(0, (int)numbers.size() - 1);
    const std::string number = numbers[pickNum(rng)];

    std::uniform_int_distribution<int> colBg(0, (int)palBg.size() - 1);
    std::uniform_int_distribution<int> colNum(0, (int)palNum.size() - 1);
    std::uniform_real_distribution<float> u01(0.0f, 1.0f);

    // Masca per-pixel pentru numar (cheia calitatii)
    std::vector<uint8_t> mask;
    buildNumberMask(mask, w, h, number, /*thicknessPx=*/3);

    const float cx = w * 0.5f, cy = h * 0.5f;
    const float R = std::min(w, h) * 0.46f;

    struct Dot { float fx, fy, rad; float alpha; };
    std::vector<Dot> dots;
    dots.reserve(4600);

    auto sampleInDisc = [&]() -> Dot {
        float a = u01(rng) * 6.2831853f;
        float rr = std::sqrt(u01(rng)) * R;
        Dot d{};
        d.fx = cx + std::cos(a) * rr;
        d.fy = cy + std::sin(a) * rr;
        d.rad = 3.5f + u01(rng) * 9.0f;   // mai mic => aspect mai “Ishihara”
        d.alpha = 0.78f + u01(rng) * 0.18f;
        return d;
        };

    // Puncte multe pentru aspect dens
    const int dotCount = 5200;
    for (int i = 0; i < dotCount; i++) dots.push_back(sampleInDisc());

    auto blendPixel = [&](int x, int y, const std::array<uint8_t, 3>& c, float alpha) {
        size_t idx = ((size_t)y * (size_t)w + (size_t)x) * 3;
        rgb[idx + 0] = (uint8_t)std::round(rgb[idx + 0] * (1.0f - alpha) + c[0] * alpha);
        rgb[idx + 1] = (uint8_t)std::round(rgb[idx + 1] * (1.0f - alpha) + c[1] * alpha);
        rgb[idx + 2] = (uint8_t)std::round(rgb[idx + 2] * (1.0f - alpha) + c[2] * alpha);
        };

    // Desenare puncte: culoarea se decide PER PIXEL din masca
    for (const auto& d : dots) 
    {
        int x0 = clampi((int)std::floor(d.fx - d.rad), 0, w - 1);
        int x1 = clampi((int)std::ceil(d.fx + d.rad), 0, w - 1);
        int y0 = clampi((int)std::floor(d.fy - d.rad), 0, h - 1);
        int y1 = clampi((int)std::ceil(d.fy + d.rad), 0, h - 1);

        float r2 = d.rad * d.rad;
        for (int y = y0; y <= y1; y++) 
            for (int x = x0; x <= x1; x++) 
            {
                float dx = (x + 0.5f) - d.fx;
                float dy = (y + 0.5f) - d.fy;
                float dist2 = dx * dx + dy * dy;
                if (dist2 > r2) continue;

                float dist = std::sqrt(dist2);
                float t = 1.0f - (dist / d.rad);
                t = std::max(0.0f, std::min(1.0f, t));

                // alfa mai mare in centru, mai mica la margine
                float alpha = d.alpha * (0.70f + 0.30f * t);

                bool isNum = mask[(size_t)y * (size_t)w + (size_t)x] != 0;
                
				auto cb = palBg[colBg(rng)];
                auto cn = palNum[colNum(rng)];

                // numar "sters"
                float mixNum = 0.3f;

                /*
                * Valori pt mixNum:
                * intre 0.30 - 0.40 => foarte sters
                * intre 0.40 - 0..55 - moderat
				* peste 0.55 => mai vizibil
                */

                std::array<uint8_t, 3> c;
                if (isNum) 
                {
                    c[0] = (uint8_t)std::round(cb[0] * (1.0f - mixNum) + cn[0] * mixNum);
                    c[1] = (uint8_t)std::round(cb[1] * (1.0f - mixNum) + cn[1] * mixNum);
                    c[2] = (uint8_t)std::round(cb[2] * (1.0f - mixNum) + cn[2] * mixNum);

                    // aspect mai natural - aprox. 8% din pixeli "cad" pe fundal
					if (u01(rng) < 0.08f) isNum = false;
                }
                else c = cb;

				// putin mai "sters prin alfa mai mica", pentru aspect mai natural
				float a = alpha * (isNum ? 0.85f : 0.65f);

				blendPixel(x, y, c, a);
            }
    }

    // Upload textura
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);

    GLint prevUnpack = 4;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prevUnpack);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);

    // Flip vertical
    for(int y = 0; y<h/2; y++) 
    {
		int opp = h - 1 - y;
        for(int x = 0; x < w * 3; x++) 
            std::swap(rgb[(size_t)y * (size_t)w * 3 + (size_t)x], 
                rgb[(size_t)opp * (size_t)w * 3 + (size_t)x]);
	}

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());

    glPixelStorei(GL_UNPACK_ALIGNMENT, prevUnpack);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glBindTexture(GL_TEXTURE_2D, 0);

    std::cout << "[TEST_PATTERN] Numar generat: " << number << "\n";
    return tex;
}

GLuint TextureLoader::loadImage(const std::string& filePath)
{
    lastError.clear();
    if (!fileExists(filePath)) 
    {
        lastError = "Fisier inexistent: " + filePath;
        return 0;
    }
    int w = 0, h = 0, channels = 0;
    stbi_set_flip_vertically_on_load(1);
    unsigned char* data = stbi_load(filePath.c_str(), &w, &h, &channels, 0);
    if (!data) 
    {
        lastError = "stbi_load a esuat.";
        return 0;
    }

    if (w <= 0 || h <= 0 || channels <= 0) 
    {
        stbi_image_free(data);
        lastError = "Imagine invalida (w/h/channels).";
        return 0;
    }

	// Determinare format in functie de numarul de canale 
    // Daca e 3, se presupune ca e format RGB; daca e 4, RGBA; daca e 1, RED.
    GLenum format = GL_RGB;
    GLenum internalFormat = GL_RGB;
    if (channels == 1) 
    {
        format = GL_RED;
        internalFormat = GL_RED;
    }
    else if (channels == 3) 
    {
        format = GL_RGB;
        internalFormat = GL_RGB;
    }
    else if (channels == 4) 
    {
        format = GL_RGBA;
        internalFormat = GL_RGBA;
    }
    else 
    {
        // Daca apare un format neasteptat, se forteazam la 4 canale ca fallback.
        stbi_image_free(data);
        lastError = "Numar canale nesuportat: " + std::to_string(channels);
        return 0;
    }

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);

    // Evitare crash/artefacte pentru latimi RGB care nu sunt multiplu de 4
    GLint prevUnpack = 4;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prevUnpack);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, w, h, 0, format, GL_UNSIGNED_BYTE, data);

    // Restabilire aliniere implicita (ca sa nu afecteze alte upload-uri)
    glPixelStorei(GL_UNPACK_ALIGNMENT, prevUnpack);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glBindTexture(GL_TEXTURE_2D, 0);
    stbi_image_free(data);

    return tex;
}