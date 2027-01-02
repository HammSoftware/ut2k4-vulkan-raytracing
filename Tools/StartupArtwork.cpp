// SPDX-License-Identifier: MPL-2.0
// From a VS x64 tools prompt at the repo root, after editing a translation:
// cl /nologo /EHsc /utf-8 /std:c++17 /Fe:build\Artwork.exe /Fo:build\ Tools\StartupArtwork.cpp gdi32.lib user32.lib
// build\Artwork.exe
// Render complete captions as images on Windows, so the splash can appear on
// other platforms before the engine's own UI, fonts or translators are ready.
// No font files or individual glyphs ship. Requires Windows East Asian fonts.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Language {
    const char* code;
    const wchar_t* text[4];
    const wchar_t* font = L"Segoe UI";
    bool rtl = false;
};

// UE2 file suffixes, including OldUnreal's partial translations.
// https://github.com/OldUnreal/OldUnreal-Localization
constexpr Language languages[] = {
    {"int", {L"Initializing game...", L"Starting Vulkan...", L"Loading scene...", L"Rendering first frame..."}},
    {"det", {L"Spiel wird initialisiert...", L"Vulkan wird gestartet...", L"Szene wird geladen...", L"Erstes Bild wird berechnet..."}},
    {"frt", {L"Initialisation du jeu...", L"Démarrage de Vulkan...", L"Chargement de la scène...", L"Rendu de la première image..."}},
    {"est", {L"Inicializando el juego...", L"Iniciando Vulkan...", L"Cargando la escena...", L"Renderizando el primer fotograma..."}},
    {"itt", {L"Inizializzazione del gioco...", L"Avvio di Vulkan...", L"Caricamento della scena...", L"Rendering del primo fotogramma..."}},
    {"rut", {L"Инициализация игры...", L"Запуск Vulkan...", L"Загрузка сцены...", L"Отрисовка первого кадра..."}},
    {"plt", {L"Inicjowanie gry...", L"Uruchamianie Vulkan...", L"Wczytywanie sceny...", L"Renderowanie pierwszej klatki..."}},
    {"ptt", {L"A iniciar o jogo...", L"A iniciar o Vulkan...", L"A carregar a cena...", L"A renderizar a primeira imagem..."}},
    {"hut", {L"A játék inicializálása...", L"A Vulkan indítása...", L"Jelenet betöltése...", L"Az első képkocka renderelése..."}},
    {"czt", {L"Inicializace hry...", L"Spouštění rozhraní Vulkan...", L"Načítání scény...", L"Vykreslování prvního snímku..."}},
    {"svt", {L"Startar spelet...", L"Startar Vulkan...", L"Läser in scenen...", L"Renderar första bildrutan..."}},
    {"ctt", {L"S'està inicialitzant el joc...", L"S'està iniciant Vulkan...", L"S'està carregant l'escena...", L"S'està renderitzant el primer fotograma..."}},
    {"nlt", {L"Spel initialiseren...", L"Vulkan starten...", L"Scène laden...", L"Eerste beeld renderen..."}},
    {"not", {L"Starter spillet...", L"Starter Vulkan...", L"Laster inn scenen...", L"Tegner første bilde..."}},
    {"jpt", {L"ゲームを初期化しています...", L"Vulkan を起動しています...", L"シーンを読み込んでいます...", L"最初のフレームを描画しています..."}, L"Yu Gothic UI"},
    {"elt", {L"Αρχικοποίηση παιχνιδιού...", L"Εκκίνηση Vulkan...", L"Φόρτωση σκηνής...", L"Απόδοση πρώτου καρέ..."}},
    {"het", {L"מאתחל את המשחק...", L"מפעיל את Vulkan...", L"טוען את הסצנה...", L"מעבד את התמונה הראשונה..."}, L"Segoe UI", true},
    {"kot", {L"게임 초기화 중...", L"Vulkan 시작 중...", L"장면 불러오는 중...", L"첫 프레임 렌더링 중..."}, L"Malgun Gothic"},
    {"smt", {L"正在初始化游戏...", L"正在启动 Vulkan...", L"正在加载场景...", L"正在渲染第一帧..."}, L"Microsoft YaHei UI"},
    {"tmt", {L"正在初始化遊戲...", L"正在啟動 Vulkan...", L"正在載入場景...", L"正在算繪第一個影格..."}, L"Microsoft JhengHei UI"}
};

struct Canvas {
    static constexpr int width = 2048, height = 192;
    HDC dc = CreateCompatibleDC(nullptr);
    DWORD* pixels = nullptr;
    HBITMAP image;
    HGDIOBJ original;

    Canvas() {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* data = nullptr;
        image = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &data, nullptr, 0);
        if (!image || !dc) throw std::runtime_error("Bitmap allocation failed");
        pixels = static_cast<DWORD*>(data);
        original = SelectObject(dc, image);
        SetTextColor(dc, RGB(255,255,255));
        SetBkMode(dc, TRANSPARENT);
    }
    ~Canvas() {
        SelectObject(dc, original);
        DeleteObject(image);
        DeleteDC(dc);
    }

    void caption(std::ostream& out, const wchar_t* text, const wchar_t* family, int size, bool rtl=false) {
        auto font = CreateFontW(-size, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, family);
        if (!font) throw std::runtime_error("Cannot create font");
        auto old = SelectObject(dc, font);
        std::vector<WORD> indices(wcslen(text));
        bool complete = GetGlyphIndicesW(dc, text, int(indices.size()), indices.data(),
            GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR &&
            std::find(indices.begin(), indices.end(), 0xffff) == indices.end();
        std::memset(pixels, 0, width * height * sizeof(DWORD));
        RECT rect{0,0,width,height};
        if (!complete || !DrawTextW(dc, text, -1, &rect,
             DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | (rtl ? DT_RTLREADING : 0))) {
            SelectObject(dc, old);
            DeleteObject(font);
            throw std::runtime_error("Check the installed language fonts");
        }
        GdiFlush();
        SelectObject(dc, old);
        DeleteObject(font);
        int x0 = width, x1 = 0, y0 = height, y1 = 0;
        for (int y=0;y<height;++y) for (int x=0;x<width;++x) if (pixels[y*width+x] & 255) {
            x0=std::min(x0,x); x1=std::max(x1,x);
            y0=std::min(y0,y); y1=std::max(y1,y);
        }
        if (x1<=x0 || y1<=y0 || x0==0 || y0==0 || x1==width-1 || y1==height-1)
            throw std::runtime_error("Clipped or empty caption");
        std::vector<int> samples;
        for (int y=y0;y<=y1;++y) for (int x=x0;x<=x1;++x)
            samples.push_back(int(((pixels[y*width+x] & 255) * 31 + 127) / 255));
        out << "{" << x1-x0+1 << "," << y1-y0+1 << ",\n    \"";
        // One printable character per run of 1..30 clear/solid pixels or
        // per intermediate coverage sample. Skip backslash and question mark.
        unsigned column=0;
        for (size_t i=0;i<samples.size();) {
            int v=samples[i++];
            if (v==0 || v==31) {
                int n=1;
                while (n<30 && i<samples.size() && samples[i]==v) { ++i; ++n; }
                v=(v ? 60 : 30)+n-1;
            } else --v;
            if (column++==106) {out << "\"\n    \""; column=1;}
            int c='#'+v;
            if (c>='?') ++c;
            if (c>='\\') ++c;
            out << char(c);
        }
        out << "\"}";
    }
};
}

int main() {
    try {
        Canvas canvas;
        std::ostringstream result;
        result << "// SPDX-License-Identifier: MPL-2.0\n"
               << "// Caption bitmaps generated by Tools/StartupArtwork.cpp. Do not edit by hand.\n"
               << "inline constexpr Caption title = ";
        canvas.caption(result, L"Vulkan for UT2K4", L"Segoe UI Semibold", 104);
        result << ";\ninline constexpr Caption credit = ";
        canvas.caption(result, L"by Hamm Software | www.hamm-software.com", L"Segoe UI", 39);
        result << ";\ninline constexpr Translation translations[] = {\n";
        for (auto& lang:languages) {
            std::cout << lang.code << '\n';
            result << "{\"" << lang.code << "\", {\n";
            for (auto text : lang.text) {
                canvas.caption(result, text, lang.font, 36, lang.rtl);
                result << ",\n";
            }
            result << "}},\n";
        }
        result << "};\n";
        std::ofstream file("Native/Bridge/StartupArtwork.inl",std::ios::binary);
        file << result.str();
        file.close();
        return file ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 2;
    }
}
