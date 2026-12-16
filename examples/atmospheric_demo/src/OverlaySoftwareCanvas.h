#pragma once

#if !defined(_WIN32)

#include <cstdint>
#include <string>
#include <vector>

namespace engine
{
/// @brief Software 2D painter used to build startup/menu/VN overlay textures on
/// platforms without Win32 GDI (Linux and other non-Windows builds).
///
/// Colours are Windows COLORREF values (0x00BBGGRR) so the shared overlay layout
/// code can pass the same RGB() values to both backends. Text is rendered with
/// stb_truetype from a TrueType font discovered at runtime.
class OverlaySoftwareCanvas final
{
  public:
    OverlaySoftwareCanvas(int width, int height);

    static int pixelsFromPointSize(int pointSize);
    static void measureText(const std::wstring& text, int pointSize, int weight,
                            unsigned int format, const wchar_t* faceName, int& outWidth,
                            int& outHeight);

    /// @brief Fills the canvas with a cover-scaled, colour-graded backdrop image.
    /// @param rgbaPixels Straight RGBA8 source pixels.
    void initializeBackdrop(const std::vector<std::uint8_t>& rgbaPixels, int sourceWidth,
                            int sourceHeight);

    void fillRect(int left, int top, int right, int bottom, std::uint32_t color);
    void fillRoundedRect(int left, int top, int right, int bottom, std::uint32_t color,
                         int radius);
    void frameRoundedRect(int left, int top, int right, int bottom, std::uint32_t color,
                          int radius);
    void drawText(const std::wstring& text, int left, int top, int right, int bottom,
                  int pointSize, int weight, unsigned int format, std::uint32_t color,
                  const wchar_t* faceName);
    void drawImage(const std::uint8_t* rgbaPixels, int sourceWidth, int sourceHeight, int left,
                   int top, int right, int bottom);

    int saveState();
    void restoreState(int state);
    void intersectClip(int left, int top, int right, int bottom);

    std::vector<std::uint8_t> toRgba(bool opaqueBackground, bool binaryAlpha) const;

    int width() const noexcept;
    int height() const noexcept;

  private:
    struct ClipRect final
    {
        int left = 0;
        int top = 0;
        int right = 0;
        int bottom = 0;
    };

    bool insideCanvas(int x, int y) const noexcept;
    bool insideClip(int x, int y) const noexcept;
    void blendPixel(int x, int y, std::uint8_t red, std::uint8_t green, std::uint8_t blue,
                    float alpha);
    ClipRect currentClip() const noexcept;

    std::vector<std::uint8_t> m_pixels;
    int m_width = 0;
    int m_height = 0;
    ClipRect m_clip{};
    std::vector<ClipRect> m_clipStack;
};
} // namespace engine

#endif
