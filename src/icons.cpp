// Tray icons and pictures for windows. The drawing itself is in glyphs.cpp and view.cpp (portable, so the
// Linux render checks show exactly this); here it only becomes HICONs and DIB sections.
#include "common.h"

#include <algorithm>

namespace {

bool g_started = false;

// The Lexend fonts are built into Juice.exe (res/fonts, RCDATA 201 Medium and 202 Bold, SIL Open Font License).
void LoadFont(int id, bool bold) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    if (!r) return;
    HGLOBAL g = LoadResource(nullptr, r);
    DWORD size = SizeofResource(nullptr, r);
    const void* data = g ? LockResource(g) : nullptr;
    if (!data || !size) return;
    if (!gfx::AddFontMemory(data, (int)size, bold)) Log(L"couldn't load the built-in font %d", id);
    // Also for GDI, so the rename field (a Windows EDIT control) can use "Lexend Medium".
    DWORD count = 0;
    AddFontMemResourceEx((void*)data, size, nullptr, &count);
}

}  // namespace

void IconsInit() {
    g_started = gfx::Startup();
    if (!g_started) {
        Log(L"GDI+ didn't start");
        return;
    }
    LoadFont(201, false);
    LoadFont(202, true);
}

void IconsShutdown() {
    if (g_started) gfx::Shutdown();
    g_started = false;
}

HICON ImageToIcon(gfx::Image& img) {
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = img.w;
    bi.bV5Height = -img.h;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP color = CreateDIBSection(screen, (BITMAPINFO*)&bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (!color || !bits) return nullptr;
    // Icons want straight (not premultiplied) alpha.
    auto* out = (uint32_t*)bits;
    for (int y = 0; y < img.h; y++)
        for (int x = 0; x < img.w; x++) {
            uint32_t p = img.At(x, y);
            int a = (int)(p >> 24);
            if (a == 0) {
                out[y * img.w + x] = 0;
                continue;
            }
            int r = std::min(255, (int)((p >> 16) & 255) * 255 / a);
            int g = std::min(255, (int)((p >> 8) & 255) * 255 / a);
            int b = std::min(255, (int)(p & 255) * 255 / a);
            out[y * img.w + x] = ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
        }
    HBITMAP mask = CreateBitmap(img.w, img.h, 1, 1, nullptr);
    ICONINFO ii{ TRUE, 0, 0, mask, color };
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(mask);
    DeleteObject(color);
    return icon;
}

HICON MakeDeviceIcon(Kind kind, int pct, COLORREF fg, COLORREF fill, int s) {
    if (!g_started || s <= 0) return nullptr;
    gfx::Image img(s, s);
    DrawRingIcon(img, kind, pct, ToArgb(fg), ToArgb(fill));
    return ImageToIcon(img);
}

HICON MakeNumberIcon(const std::wstring& text, COLORREF color, int s) {
    if (!g_started || s <= 0) return nullptr;
    gfx::Image img(s, s);
    DrawNumberIcon(img, text, ToArgb(color));
    return ImageToIcon(img);
}

bool Canvas32::Ensure(int width, int height) {
    width = std::max(1, width);
    height = std::max(1, height);
    if (dc && w == width && h == height) return true;
    Free();
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = width;
    bi.bmiHeader.biHeight = -height;   // top-down, like gfx::Image
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    HDC screen = GetDC(nullptr);
    dc = CreateCompatibleDC(screen);
    bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (!dc || !bmp || !bits) {
        Free();
        return false;
    }
    old = SelectObject(dc, bmp);
    w = width;
    h = height;
    img.reset(new gfx::Image(w, h, bits, w * 4));
    return true;
}

void Canvas32::Free() {
    img.reset();
    if (dc && old) SelectObject(dc, old);
    if (bmp) DeleteObject(bmp);
    if (dc) DeleteDC(dc);
    dc = nullptr;
    bmp = nullptr;
    old = nullptr;
    bits = nullptr;
    w = h = 0;
}
