#if !defined(_WIN32)

#include "OverlaySoftwareCanvas.h"

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wtype-limits"
#endif
#include <stb_truetype.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

namespace engine
{
namespace
{
// Win32 DrawTextW format bits used by the shared StartupFlowOverlay layout code.
constexpr unsigned int kFormatCenter = 0x00000001u;
constexpr unsigned int kFormatRight = 0x00000002u;
constexpr unsigned int kFormatVCenter = 0x00000004u;
constexpr unsigned int kFormatWordBreak = 0x00000010u;
constexpr unsigned int kFormatSingleLine = 0x00000020u;

constexpr int kSemiboldWeight = 600;

struct GlyphBitmap final
{
    int width = 0;
    int height = 0;
    int xOffset = 0;
    int yOffset = 0;
    std::vector<std::uint8_t> coverage;
};

struct FontFace final
{
    bool loaded = false;
    std::vector<unsigned char> bytes;
    stbtt_fontinfo info{};
};

struct FontMetrics final
{
    float ascent = 0.0f;
    float descent = 0.0f;
    float lineGap = 0.0f;
    int lineHeight = 1;
};

struct TextLine final
{
    std::u32string text;
    int width = 0;
};

struct TextExtent final
{
    int width = 1;
    int height = 1;
};

bool isReadableFile(const std::filesystem::path& path)
{
    std::error_code error;
    return !path.empty() && std::filesystem::is_regular_file(path, error);
}

bool loadFirstAvailableFont(FontFace& face, const std::vector<std::filesystem::path>& candidates)
{
    for (const std::filesystem::path& path : candidates)
    {
        if (!isReadableFile(path))
        {
            continue;
        }

        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
        {
            continue;
        }

        std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)),
                                         std::istreambuf_iterator<char>());
        if (bytes.empty())
        {
            continue;
        }

        stbtt_fontinfo info{};
        const int offset = stbtt_GetFontOffsetForIndex(bytes.data(), 0);
        if (offset < 0 || !stbtt_InitFont(&info, bytes.data(), offset))
        {
            continue;
        }

        face.bytes = std::move(bytes);
        face.info = info;
        face.loaded = true;
        return true;
    }

    return false;
}

std::vector<std::filesystem::path> regularFontCandidates()
{
    std::vector<std::filesystem::path> candidates;
    if (const char* env = std::getenv("ENGINE_UI_FONT"); env != nullptr && env[0] != '\0')
    {
        candidates.emplace_back(env);
    }

#if defined(ENGINE_SOURCE_DIR)
    candidates.emplace_back(std::filesystem::path(ENGINE_SOURCE_DIR) / "external" / "imgui" /
                            "misc" / "fonts" / "Karla-Regular.ttf");
    candidates.emplace_back(std::filesystem::path(ENGINE_SOURCE_DIR) / "external" / "imgui" /
                            "misc" / "fonts" / "DroidSans.ttf");
#endif

    candidates.emplace_back("/usr/share/fonts/noto/NotoSans-Regular.ttf");
    candidates.emplace_back("/usr/share/fonts/liberation/LiberationSans-Regular.ttf");
    candidates.emplace_back("/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf");
    candidates.emplace_back("/usr/share/fonts/TTF/DejaVuSans.ttf");
    candidates.emplace_back("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
    candidates.emplace_back("/usr/share/fonts/TTF/LiberationSans-Regular.ttf");
    candidates.emplace_back("/usr/share/fonts/truetype/freefont/FreeSans.ttf");
    return candidates;
}

std::vector<std::filesystem::path> monospaceFontCandidates()
{
    std::vector<std::filesystem::path> candidates;
    if (const char* env = std::getenv("ENGINE_UI_FONT"); env != nullptr && env[0] != '\0')
    {
        candidates.emplace_back(env);
    }

#if defined(ENGINE_SOURCE_DIR)
    candidates.emplace_back(std::filesystem::path(ENGINE_SOURCE_DIR) / "external" / "imgui" /
                            "misc" / "fonts" / "Cousine-Regular.ttf");
#endif

    candidates.emplace_back("/usr/share/fonts/liberation/LiberationMono-Regular.ttf");
    candidates.emplace_back("/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf");
    candidates.emplace_back("/usr/share/fonts/TTF/DejaVuSansMono.ttf");
    candidates.emplace_back("/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf");
    candidates.emplace_back("/usr/share/fonts/noto/NotoSansMono-Regular.ttf");
    return candidates;
}

std::vector<std::filesystem::path> scanSystemFontRoots()
{
    std::vector<std::filesystem::path> found;
    for (const char* root : {"/usr/share/fonts", "/usr/local/share/fonts"})
    {
        std::error_code error;
        if (!std::filesystem::exists(root, error))
        {
            continue;
        }

        for (const std::filesystem::directory_entry& entry :
             std::filesystem::recursive_directory_iterator(root, error))
        {
            if (error)
            {
                break;
            }
            if (!entry.is_regular_file(error))
            {
                continue;
            }

            const std::string extension = entry.path().extension().string();
            if (extension == ".ttf" || extension == ".otf")
            {
                found.push_back(entry.path());
            }
        }
    }

    std::sort(found.begin(), found.end(),
              [](const std::filesystem::path& left, const std::filesystem::path& right)
              {
                  const auto score = [](const std::filesystem::path& path)
                  {
                      const std::string file = path.filename().string();
                      int value = 0;
                      if (file.find("Sans") != std::string::npos)
                      {
                          value -= 4;
                      }
                      if (file.find("Regular") != std::string::npos)
                      {
                          value -= 2;
                      }
                      if (file.find("Bold") != std::string::npos ||
                          file.find("Italic") != std::string::npos ||
                          file.find("Oblique") != std::string::npos)
                      {
                          value += 4;
                      }
                      return value;
                  };
                  const int leftScore = score(left);
                  const int rightScore = score(right);
                  if (leftScore != rightScore)
                  {
                      return leftScore < rightScore;
                  }
                  return left.generic_string() < right.generic_string();
              });
    return found;
}

std::uint64_t glyphCacheKey(char32_t codepoint, int pixelHeight)
{
    return (static_cast<std::uint64_t>(codepoint) << 20) |
           static_cast<std::uint64_t>(pixelHeight & 0xFFFFF);
}

class FontManager final
{
  public:
    static FontManager& instance()
    {
        static FontManager manager;
        return manager;
    }

    void ensureLoaded()
    {
        if (m_loaded)
        {
            return;
        }

        if (!loadFirstAvailableFont(m_regular, regularFontCandidates()))
        {
            const std::vector<std::filesystem::path> scanned = scanSystemFontRoots();
            if (!loadFirstAvailableFont(m_regular, scanned))
            {
                throw std::runtime_error(
                    "No TrueType UI font found for the Linux overlay painter. Set "
                    "ENGINE_UI_FONT to a .ttf path or install fonts (e.g. noto-fonts or "
                    "ttf-liberation).");
            }
        }

        if (!loadFirstAvailableFont(m_monospace, monospaceFontCandidates()))
        {
            m_monospace = m_regular;
        }

        m_loaded = true;
    }

    FontFace& face(bool monospace)
    {
        ensureLoaded();
        return monospace ? m_monospace : m_regular;
    }

    float scaleForPixelHeight(FontFace& font, int pixelHeight)
    {
        return stbtt_ScaleForPixelHeight(&font.info,
                                         static_cast<float>(std::max(1, pixelHeight)));
    }

    FontMetrics metrics(FontFace& font, int pixelHeight)
    {
        const float scale = scaleForPixelHeight(font, pixelHeight);
        int ascent = 0;
        int descent = 0;
        int lineGap = 0;
        stbtt_GetFontVMetrics(&font.info, &ascent, &descent, &lineGap);
        FontMetrics result{};
        result.ascent = static_cast<float>(ascent) * scale;
        result.descent = static_cast<float>(descent) * scale;
        result.lineGap = static_cast<float>(lineGap) * scale;
        result.lineHeight =
            std::max(1, static_cast<int>(std::ceil(result.ascent - result.descent +
                                                   result.lineGap)));
        return result;
    }

    int codepointAdvance(FontFace& font, int pixelHeight, char32_t codepoint)
    {
        const std::uint64_t key = glyphCacheKey(codepoint, pixelHeight);
        const auto cached = m_advances.find(key);
        if (cached != m_advances.end())
        {
            return cached->second;
        }

        const float scale = scaleForPixelHeight(font, pixelHeight);
        int advanceUnits = 0;
        int leftSideBearing = 0;
        stbtt_GetCodepointHMetrics(&font.info, static_cast<int>(codepoint), &advanceUnits,
                                   &leftSideBearing);
        const int pixels =
            std::max(0, static_cast<int>(std::lround(static_cast<float>(advanceUnits) * scale)));
        m_advances.emplace(key, pixels);
        return pixels;
    }

    const GlyphBitmap& glyph(FontFace& font, int pixelHeight, char32_t codepoint)
    {
        const std::uint64_t key = glyphCacheKey(codepoint, pixelHeight);
        const auto cached = m_glyphs.find(key);
        if (cached != m_glyphs.end())
        {
            return cached->second;
        }

        GlyphBitmap glyphBitmap{};
        if (codepoint != U' ')
        {
            const float scale = scaleForPixelHeight(font, pixelHeight);
            unsigned char* bitmap = stbtt_GetCodepointBitmap(
                &font.info, scale, scale, static_cast<int>(codepoint), &glyphBitmap.width,
                &glyphBitmap.height, &glyphBitmap.xOffset, &glyphBitmap.yOffset);
            if (bitmap != nullptr && glyphBitmap.width > 0 && glyphBitmap.height > 0)
            {
                const std::size_t byteCount =
                    static_cast<std::size_t>(glyphBitmap.width) *
                    static_cast<std::size_t>(glyphBitmap.height);
                glyphBitmap.coverage.assign(bitmap, bitmap + byteCount);
            }
            if (bitmap != nullptr)
            {
                stbtt_FreeBitmap(bitmap, nullptr);
            }
        }

        return m_glyphs.emplace(key, std::move(glyphBitmap)).first->second;
    }

  private:
    FontManager() = default;

    bool m_loaded = false;
    FontFace m_regular{};
    FontFace m_monospace{};
    std::unordered_map<std::uint64_t, int> m_advances;
    std::unordered_map<std::uint64_t, GlyphBitmap> m_glyphs;
};

bool faceNameIsMonospace(const wchar_t* faceName)
{
    if (faceName == nullptr)
    {
        return false;
    }

    const std::wstring face{faceName};
    return face.find(L"Consolas") != std::wstring::npos ||
           face.find(L"Mono") != std::wstring::npos;
}

std::u32string toCodepoints(const std::wstring& text)
{
    std::u32string codepoints;
    codepoints.reserve(text.size());
    for (const wchar_t character : text)
    {
        codepoints.push_back(static_cast<char32_t>(character));
    }
    return codepoints;
}

int codepointWidth(FontManager& manager, FontFace& font, int pixelHeight, char32_t codepoint)
{
    return manager.codepointAdvance(font, pixelHeight, codepoint);
}

int textWidth(FontManager& manager, FontFace& font, int pixelHeight,
              const std::u32string& text)
{
    int width = 0;
    for (const char32_t codepoint : text)
    {
        width += codepointWidth(manager, font, pixelHeight, codepoint);
    }
    return width;
}

void appendParagraphLines(FontManager& manager, FontFace& font, int pixelHeight,
                          const std::u32string& paragraph, bool wrap, int maxWidth,
                          std::vector<TextLine>& lines)
{
    if (!wrap || maxWidth <= 0)
    {
        lines.push_back(TextLine{paragraph, textWidth(manager, font, pixelHeight, paragraph)});
        return;
    }

    if (paragraph.empty())
    {
        lines.push_back(TextLine{});
        return;
    }

    const int spaceWidth = codepointWidth(manager, font, pixelHeight, U' ');
    std::u32string current;
    int currentWidth = 0;
    bool wroteLine = false;

    const auto flushCurrent = [&]()
    {
        lines.push_back(TextLine{current, currentWidth});
        current.clear();
        currentWidth = 0;
        wroteLine = true;
    };

    std::size_t index = 0;
    while (index < paragraph.size())
    {
        while (index < paragraph.size() && paragraph[index] == U' ')
        {
            ++index;
        }
        if (index >= paragraph.size())
        {
            break;
        }

        const std::size_t wordStart = index;
        while (index < paragraph.size() && paragraph[index] != U' ')
        {
            ++index;
        }
        const std::u32string word = paragraph.substr(wordStart, index - wordStart);
        const int wordWidth = textWidth(manager, font, pixelHeight, word);
        const bool hasFollowingSpace = index < paragraph.size();

        if (currentWidth > 0 && currentWidth + wordWidth > maxWidth)
        {
            flushCurrent();
        }

        if (wordWidth > maxWidth && currentWidth == 0)
        {
            std::u32string chunk;
            int chunkWidth = 0;
            for (const char32_t codepoint : word)
            {
                const int advance = codepointWidth(manager, font, pixelHeight, codepoint);
                if (chunkWidth > 0 && chunkWidth + advance > maxWidth)
                {
                    current = chunk;
                    currentWidth = chunkWidth;
                    flushCurrent();
                    chunk.clear();
                    chunkWidth = 0;
                }
                chunk.push_back(codepoint);
                chunkWidth += advance;
            }
            current = chunk;
            currentWidth = chunkWidth;
        }
        else
        {
            current += word;
            currentWidth += wordWidth;
        }

        if (hasFollowingSpace)
        {
            if (currentWidth + spaceWidth <= maxWidth)
            {
                current.push_back(U' ');
                currentWidth += spaceWidth;
            }
            else
            {
                flushCurrent();
            }
        }
    }

    if (!current.empty() || !wroteLine)
    {
        flushCurrent();
    }
    else if (!lines.empty())
    {
        const TextLine& last = lines.back();
        if (last.text.empty())
        {
            lines.pop_back();
        }
    }
}

std::vector<TextLine> layoutText(FontManager& manager, FontFace& font, int pixelHeight,
                                 const std::wstring& text, bool wrap, int maxWidth)
{
    const std::u32string codepoints = toCodepoints(text);
    std::vector<TextLine> lines;
    std::u32string paragraph;

    for (const char32_t codepoint : codepoints)
    {
        if (codepoint == U'\n')
        {
            appendParagraphLines(manager, font, pixelHeight, paragraph, wrap, maxWidth, lines);
            paragraph.clear();
            continue;
        }
        if (codepoint == U'\r')
        {
            continue;
        }
        paragraph.push_back(codepoint);
    }

    appendParagraphLines(manager, font, pixelHeight, paragraph, wrap, maxWidth, lines);
    if (lines.empty())
    {
        lines.push_back(TextLine{});
    }
    return lines;
}

TextExtent measureTextExtent(const std::wstring& text, int pointSize, unsigned int format,
                             const wchar_t* faceName)
{
    FontManager& manager = FontManager::instance();
    FontFace& font = manager.face(faceNameIsMonospace(faceName));
    const int pixelHeight = std::max(1, (pointSize * 96 + 36) / 72);
    const FontMetrics metrics = manager.metrics(font, pixelHeight);
    const bool wrap = (format & kFormatWordBreak) != 0 &&
                      (format & kFormatSingleLine) == 0;
    const std::vector<TextLine> lines =
        layoutText(manager, font, pixelHeight, text, wrap, wrap ? 1 : 0);

    int widest = 0;
    for (const TextLine& line : lines)
    {
        widest = std::max(widest, line.width);
    }

    TextExtent extent{};
    extent.width = std::max(1, widest);
    extent.height =
        std::max(1, static_cast<int>(lines.size()) * std::max(1, metrics.lineHeight));
    return extent;
}

float roundedRectCoverage(float pixelX, float pixelY, float left, float top, float right,
                          float bottom, float radius)
{
    const float halfWidth = (right - left) * 0.5f;
    const float halfHeight = (bottom - top) * 0.5f;
    if (halfWidth <= 0.0f || halfHeight <= 0.0f)
    {
        return 0.0f;
    }

    const float clampedRadius = std::clamp(radius, 0.0f, std::min(halfWidth, halfHeight));
    const float centerX = (left + right) * 0.5f;
    const float centerY = (top + bottom) * 0.5f;
    const float dx = std::fabs(pixelX - centerX) - (halfWidth - clampedRadius);
    const float dy = std::fabs(pixelY - centerY) - (halfHeight - clampedRadius);
    const float outsideX = std::max(dx, 0.0f);
    const float outsideY = std::max(dy, 0.0f);
    const float outside = std::sqrt(outsideX * outsideX + outsideY * outsideY);
    const float inside = std::min(std::max(dx, dy), 0.0f);
    const float distance = outside + inside - clampedRadius;
    return std::clamp(0.5f - distance, 0.0f, 1.0f);
}

void unpackColor(std::uint32_t color, std::uint8_t& red, std::uint8_t& green,
                 std::uint8_t& blue)
{
    red = static_cast<std::uint8_t>(color & 0xFFu);
    green = static_cast<std::uint8_t>((color >> 8) & 0xFFu);
    blue = static_cast<std::uint8_t>((color >> 16) & 0xFFu);
}
} // namespace

OverlaySoftwareCanvas::OverlaySoftwareCanvas(int width, int height)
    : m_pixels(static_cast<std::size_t>(std::max(width, 0)) *
                   static_cast<std::size_t>(std::max(height, 0)) * 4u,
               0),
      m_width(std::max(width, 0)), m_height(std::max(height, 0)),
      m_clip{0, 0, m_width, m_height}, m_clipStack{}
{
}

int OverlaySoftwareCanvas::pixelsFromPointSize(int pointSize)
{
    return std::max(1, (pointSize * 96 + 36) / 72);
}

void OverlaySoftwareCanvas::measureText(const std::wstring& text, int pointSize, int weight,
                                        unsigned int format, const wchar_t* faceName,
                                        int& outWidth, int& outHeight)
{
    (void)weight;
    const TextExtent extent = measureTextExtent(text, pointSize, format, faceName);
    outWidth = extent.width;
    outHeight = extent.height;
}

void OverlaySoftwareCanvas::initializeBackdrop(const std::vector<std::uint8_t>& rgbaPixels,
                                               int sourceWidth, int sourceHeight)
{
    if (sourceWidth <= 0 || sourceHeight <= 0 || m_width <= 0 || m_height <= 0 ||
        rgbaPixels.size() < static_cast<std::size_t>(sourceWidth) *
                               static_cast<std::size_t>(sourceHeight) * 4u)
    {
        return;
    }

    const float sourceW = static_cast<float>(sourceWidth);
    const float sourceH = static_cast<float>(sourceHeight);
    const float scale = std::max(static_cast<float>(m_width) / sourceW,
                                 static_cast<float>(m_height) / sourceH);
    const float sampleWidth = static_cast<float>(m_width) / scale;
    const float sampleHeight = static_cast<float>(m_height) / scale;
    const float xOffset = (sourceW - sampleWidth) * 0.5f;
    const float yOffset = (sourceH - sampleHeight) * 0.5f;

    for (int y = 0; y < m_height; ++y)
    {
        const float sourceY =
            yOffset + ((static_cast<float>(y) + 0.5f) / static_cast<float>(m_height)) * sampleHeight;
        const int sampleY = std::clamp(static_cast<int>(sourceY), 0, sourceHeight - 1);
        for (int x = 0; x < m_width; ++x)
        {
            const float sourceX =
                xOffset +
                ((static_cast<float>(x) + 0.5f) / static_cast<float>(m_width)) * sampleWidth;
            const int sampleX = std::clamp(static_cast<int>(sourceX), 0, sourceWidth - 1);

            const std::size_t sourceIndex =
                (static_cast<std::size_t>(sampleY) * static_cast<std::size_t>(sourceWidth) +
                 static_cast<std::size_t>(sampleX)) *
                4u;
            const float red = static_cast<float>(rgbaPixels[sourceIndex + 0]) / 255.0f;
            const float green = static_cast<float>(rgbaPixels[sourceIndex + 1]) / 255.0f;
            const float blue = static_cast<float>(rgbaPixels[sourceIndex + 2]) / 255.0f;
            const float luminance = red * 0.299f + green * 0.587f + blue * 0.114f;

            const float gradedRed = ((red * 0.86f + luminance * 0.14f) * 0.74f) + 0.03f;
            const float gradedGreen = ((green * 0.86f + luminance * 0.14f) * 0.74f) + 0.04f;
            const float gradedBlue = ((blue * 0.86f + luminance * 0.14f) * 0.74f) + 0.05f;

            const std::size_t destinationIndex =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(m_width) +
                 static_cast<std::size_t>(x)) *
                4u;
            m_pixels[destinationIndex + 0] = static_cast<std::uint8_t>(
                std::clamp(gradedRed, 0.0f, 1.0f) * 255.0f + 0.5f);
            m_pixels[destinationIndex + 1] = static_cast<std::uint8_t>(
                std::clamp(gradedGreen, 0.0f, 1.0f) * 255.0f + 0.5f);
            m_pixels[destinationIndex + 2] = static_cast<std::uint8_t>(
                std::clamp(gradedBlue, 0.0f, 1.0f) * 255.0f + 0.5f);
            m_pixels[destinationIndex + 3] = 255;
        }
    }
}

bool OverlaySoftwareCanvas::insideCanvas(int x, int y) const noexcept
{
    return x >= 0 && y >= 0 && x < m_width && y < m_height;
}

bool OverlaySoftwareCanvas::insideClip(int x, int y) const noexcept
{
    return x >= m_clip.left && x < m_clip.right && y >= m_clip.top && y < m_clip.bottom;
}

OverlaySoftwareCanvas::ClipRect OverlaySoftwareCanvas::currentClip() const noexcept
{
    return m_clip;
}

void OverlaySoftwareCanvas::blendPixel(int x, int y, std::uint8_t red, std::uint8_t green,
                                       std::uint8_t blue, float alpha)
{
    if (alpha <= 0.0f || !insideCanvas(x, y) || !insideClip(x, y))
    {
        return;
    }

    const float clampedAlpha = std::clamp(alpha, 0.0f, 1.0f);
    const std::size_t index =
        (static_cast<std::size_t>(y) * static_cast<std::size_t>(m_width) +
         static_cast<std::size_t>(x)) *
        4u;
    const float inverse = 1.0f - clampedAlpha;
    m_pixels[index + 0] = static_cast<std::uint8_t>(
        std::clamp(static_cast<float>(m_pixels[index + 0]) * inverse +
                       static_cast<float>(red) * clampedAlpha,
                   0.0f, 255.0f) +
        0.5f);
    m_pixels[index + 1] = static_cast<std::uint8_t>(
        std::clamp(static_cast<float>(m_pixels[index + 1]) * inverse +
                       static_cast<float>(green) * clampedAlpha,
                   0.0f, 255.0f) +
        0.5f);
    m_pixels[index + 2] = static_cast<std::uint8_t>(
        std::clamp(static_cast<float>(m_pixels[index + 2]) * inverse +
                       static_cast<float>(blue) * clampedAlpha,
                   0.0f, 255.0f) +
        0.5f);
    m_pixels[index + 3] = 255;
}

void OverlaySoftwareCanvas::fillRect(int left, int top, int right, int bottom,
                                     std::uint32_t color)
{
    const int clippedLeft = std::max({left, m_clip.left, 0});
    const int clippedTop = std::max({top, m_clip.top, 0});
    const int clippedRight = std::min({right, m_clip.right, m_width});
    const int clippedBottom = std::min({bottom, m_clip.bottom, m_height});
    if (clippedLeft >= clippedRight || clippedTop >= clippedBottom)
    {
        return;
    }

    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
    unpackColor(color, red, green, blue);
    for (int y = clippedTop; y < clippedBottom; ++y)
    {
        std::uint8_t* row =
            m_pixels.data() +
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(m_width) +
             static_cast<std::size_t>(clippedLeft)) *
                4u;
        for (int x = clippedLeft; x < clippedRight; ++x)
        {
            row[0] = red;
            row[1] = green;
            row[2] = blue;
            row[3] = 255;
            row += 4;
        }
    }
}

void OverlaySoftwareCanvas::fillRoundedRect(int left, int top, int right, int bottom,
                                            std::uint32_t color, int radius)
{
    const int clippedLeft = std::max({left, m_clip.left, 0});
    const int clippedTop = std::max({top, m_clip.top, 0});
    const int clippedRight = std::min({right, m_clip.right, m_width});
    const int clippedBottom = std::min({bottom, m_clip.bottom, m_height});
    if (clippedLeft >= clippedRight || clippedTop >= clippedBottom)
    {
        return;
    }

    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
    unpackColor(color, red, green, blue);
    for (int y = clippedTop; y < clippedBottom; ++y)
    {
        for (int x = clippedLeft; x < clippedRight; ++x)
        {
            const float coverage = roundedRectCoverage(static_cast<float>(x) + 0.5f,
                                                       static_cast<float>(y) + 0.5f,
                                                       static_cast<float>(left),
                                                       static_cast<float>(top),
                                                       static_cast<float>(right),
                                                       static_cast<float>(bottom),
                                                       static_cast<float>(radius));
            if (coverage > 0.0f)
            {
                blendPixel(x, y, red, green, blue, coverage);
            }
        }
    }
}

void OverlaySoftwareCanvas::frameRoundedRect(int left, int top, int right, int bottom,
                                             std::uint32_t color, int radius)
{
    const int clippedLeft = std::max({left, m_clip.left, 0});
    const int clippedTop = std::max({top, m_clip.top, 0});
    const int clippedRight = std::min({right, m_clip.right, m_width});
    const int clippedBottom = std::min({bottom, m_clip.bottom, m_height});
    if (clippedLeft >= clippedRight || clippedTop >= clippedBottom)
    {
        return;
    }

    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
    unpackColor(color, red, green, blue);
    const float innerRadius = std::max(0.0f, static_cast<float>(radius) - 1.0f);
    for (int y = clippedTop; y < clippedBottom; ++y)
    {
        for (int x = clippedLeft; x < clippedRight; ++x)
        {
            const float pixelX = static_cast<float>(x) + 0.5f;
            const float pixelY = static_cast<float>(y) + 0.5f;
            const float outer =
                roundedRectCoverage(pixelX, pixelY, static_cast<float>(left),
                                    static_cast<float>(top), static_cast<float>(right),
                                    static_cast<float>(bottom), static_cast<float>(radius));
            const float inner =
                roundedRectCoverage(pixelX, pixelY, static_cast<float>(left) + 1.0f,
                                    static_cast<float>(top) + 1.0f,
                                    static_cast<float>(right) - 1.0f,
                                    static_cast<float>(bottom) - 1.0f, innerRadius);
            const float coverage = std::max(0.0f, outer - inner);
            if (coverage > 0.0f)
            {
                blendPixel(x, y, red, green, blue, coverage);
            }
        }
    }
}

void OverlaySoftwareCanvas::drawText(const std::wstring& text, int left, int top, int right,
                                     int bottom, int pointSize, int weight, unsigned int format,
                                     std::uint32_t color, const wchar_t* faceName)
{
    const int boundsWidth = right - left;
    const int boundsHeight = bottom - top;
    if (boundsWidth <= 0 || boundsHeight <= 0 || text.empty())
    {
        return;
    }

    FontManager& manager = FontManager::instance();
    const bool monospace = faceNameIsMonospace(faceName);
    FontFace& font = manager.face(monospace);
    const int pixelHeight = pixelsFromPointSize(pointSize);
    const FontMetrics metrics = manager.metrics(font, pixelHeight);
    const bool wrap = (format & kFormatWordBreak) != 0 &&
                      (format & kFormatSingleLine) == 0;

    const std::vector<TextLine> lines =
        layoutText(manager, font, pixelHeight, text, wrap, boundsWidth);

    const int savedState = saveState();
    intersectClip(left, top, right, bottom);

    const int totalHeight = static_cast<int>(lines.size()) * std::max(1, metrics.lineHeight);
    int lineTop = top;
    if ((format & kFormatVCenter) != 0)
    {
        lineTop = top + (boundsHeight - totalHeight) / 2;
    }

    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
    unpackColor(color, red, green, blue);
    const bool bold = weight >= kSemiboldWeight;
    const int boldOffset = std::max(1, pixelHeight / 28);

    for (const TextLine& line : lines)
    {
        int lineLeft = left;
        if ((format & kFormatCenter) != 0)
        {
            lineLeft = left + (boundsWidth - line.width) / 2;
        }
        else if ((format & kFormatRight) != 0)
        {
            lineLeft = right - line.width;
        }

        const int baseline =
            lineTop + static_cast<int>(std::lround(metrics.ascent));
        int penX = lineLeft;
        for (const char32_t codepoint : line.text)
        {
            const int advance = manager.codepointAdvance(font, pixelHeight, codepoint);
            if (codepoint != U' ')
            {
                const GlyphBitmap& glyph = manager.glyph(font, pixelHeight, codepoint);
                if (glyph.width > 0 && glyph.height > 0)
                {
                    for (int glyphY = 0; glyphY < glyph.height; ++glyphY)
                    {
                        const int targetY = baseline + glyph.yOffset + glyphY;
                        for (int glyphX = 0; glyphX < glyph.width; ++glyphX)
                        {
                            const std::uint8_t coverage =
                                glyph.coverage[static_cast<std::size_t>(glyphY) *
                                                   static_cast<std::size_t>(glyph.width) +
                                               static_cast<std::size_t>(glyphX)];
                            if (coverage == 0)
                            {
                                continue;
                            }

                            const float alpha = static_cast<float>(coverage) / 255.0f;
                            const int targetX = penX + glyph.xOffset + glyphX;
                            blendPixel(targetX, targetY, red, green, blue, alpha);
                            if (bold)
                            {
                                blendPixel(targetX + boldOffset, targetY, red, green, blue,
                                           alpha);
                            }
                        }
                    }
                }
            }
            penX += advance;
        }

        lineTop += std::max(1, metrics.lineHeight);
    }

    restoreState(savedState);
}

void OverlaySoftwareCanvas::drawImage(const std::uint8_t* rgbaPixels, int sourceWidth,
                                      int sourceHeight, int left, int top, int right,
                                      int bottom)
{
    if (rgbaPixels == nullptr || sourceWidth <= 0 || sourceHeight <= 0)
    {
        return;
    }

    const int destinationWidth = right - left;
    const int destinationHeight = bottom - top;
    if (destinationWidth <= 0 || destinationHeight <= 0)
    {
        return;
    }

    const int clippedLeft = std::max({left, m_clip.left, 0});
    const int clippedTop = std::max({top, m_clip.top, 0});
    const int clippedRight = std::min({right, m_clip.right, m_width});
    const int clippedBottom = std::min({bottom, m_clip.bottom, m_height});
    if (clippedLeft >= clippedRight || clippedTop >= clippedBottom)
    {
        return;
    }

    const std::uint64_t stepX =
        (static_cast<std::uint64_t>(sourceWidth) << 32) /
        static_cast<std::uint64_t>(destinationWidth);
    const std::uint64_t stepY =
        (static_cast<std::uint64_t>(sourceHeight) << 32) /
        static_cast<std::uint64_t>(destinationHeight);
    const std::uint64_t startX =
        (static_cast<std::uint64_t>(clippedLeft - left) * static_cast<std::uint64_t>(sourceWidth)
         << 32) /
        static_cast<std::uint64_t>(destinationWidth);
    std::uint64_t posY =
        (static_cast<std::uint64_t>(clippedTop - top) * static_cast<std::uint64_t>(sourceHeight)
         << 32) /
        static_cast<std::uint64_t>(destinationHeight);

    for (int y = clippedTop; y < clippedBottom; ++y, posY += stepY)
    {
        const int sampleY = std::clamp(static_cast<int>(posY >> 32), 0, sourceHeight - 1);
        const std::uint8_t* sourceRow =
            rgbaPixels + static_cast<std::size_t>(sampleY) * static_cast<std::size_t>(sourceWidth) *
                             4u;
        std::uint8_t* destinationRow =
            m_pixels.data() +
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(m_width) +
             static_cast<std::size_t>(clippedLeft)) *
                4u;
        std::uint64_t posX = startX;
        for (int x = clippedLeft; x < clippedRight; ++x, posX += stepX, destinationRow += 4)
        {
            const int sampleX = std::clamp(static_cast<int>(posX >> 32), 0, sourceWidth - 1);
            const std::uint8_t* sourcePixel =
                sourceRow + static_cast<std::size_t>(sampleX) * 4u;
            const unsigned int alpha = sourcePixel[3];
            if (alpha == 0)
            {
                continue;
            }
            if (alpha == 255)
            {
                destinationRow[0] = sourcePixel[0];
                destinationRow[1] = sourcePixel[1];
                destinationRow[2] = sourcePixel[2];
                destinationRow[3] = 255;
                continue;
            }
            const unsigned int inverse = 255u - alpha;
            destinationRow[0] = static_cast<std::uint8_t>(
                (destinationRow[0] * inverse + sourcePixel[0] * alpha + 127u) / 255u);
            destinationRow[1] = static_cast<std::uint8_t>(
                (destinationRow[1] * inverse + sourcePixel[1] * alpha + 127u) / 255u);
            destinationRow[2] = static_cast<std::uint8_t>(
                (destinationRow[2] * inverse + sourcePixel[2] * alpha + 127u) / 255u);
            destinationRow[3] = 255;
        }
    }
}

int OverlaySoftwareCanvas::saveState()
{
    m_clipStack.push_back(m_clip);
    return static_cast<int>(m_clipStack.size());
}

void OverlaySoftwareCanvas::restoreState(int state)
{
    if (state <= 0 || state > static_cast<int>(m_clipStack.size()))
    {
        return;
    }

    m_clip = m_clipStack[static_cast<std::size_t>(state - 1)];
    m_clipStack.resize(static_cast<std::size_t>(state - 1));
}

void OverlaySoftwareCanvas::intersectClip(int left, int top, int right, int bottom)
{
    m_clip.left = std::max({m_clip.left, left, 0});
    m_clip.top = std::max({m_clip.top, top, 0});
    m_clip.right = std::min({m_clip.right, right, m_width});
    m_clip.bottom = std::min({m_clip.bottom, bottom, m_height});
    if (m_clip.left > m_clip.right)
    {
        m_clip.left = m_clip.right;
    }
    if (m_clip.top > m_clip.bottom)
    {
        m_clip.top = m_clip.bottom;
    }
}

std::vector<std::uint8_t> OverlaySoftwareCanvas::toRgba(bool opaqueBackground,
                                                        bool binaryAlpha) const
{
    if (opaqueBackground && !binaryAlpha)
    {
        return m_pixels;
    }

    std::vector<std::uint8_t> rgbaPixels = m_pixels;
    const std::size_t pixelCount =
        static_cast<std::size_t>(m_width) * static_cast<std::size_t>(m_height);
    std::uint8_t* pixel = rgbaPixels.data();
    for (std::size_t index = 0; index < pixelCount; ++index, pixel += 4)
    {
        const std::uint8_t red = pixel[0];
        const std::uint8_t green = pixel[1];
        const std::uint8_t blue = pixel[2];
        if (binaryAlpha)
        {
            pixel[3] = (red != 0 || green != 0 || blue != 0) ? 255 : 0;
        }
        else
        {
            const std::uint8_t maxRG = red > green ? red : green;
            pixel[3] = maxRG > blue ? maxRG : blue;
        }
    }

    return rgbaPixels;
}

int OverlaySoftwareCanvas::width() const noexcept
{
    return m_width;
}

int OverlaySoftwareCanvas::height() const noexcept
{
    return m_height;
}
} // namespace engine

#endif
