// ==WindhawkMod==
// @id              sticky-monitor-borders
// @name            Sticky Monitor Borders
// @description     Регулируемое сопротивление курсора на границах мониторов с анимациями перехода
// @version         2.0.0
// @author          Kozzzigod
// @include         explorer.exe
// @compilerOptions -luser32 -lgdi32
// ==/WindhawkMod==

// ==WindhawkModReadme==
/*
# Sticky Monitor Borders

Создаёт настраиваемый барьер на стыке между мониторами и рисует плавные визуальные эффекты:
* **Свечение у края** — растёт по мере «продавливания» границы.
* **Анимация прорыва** — волна, световой портал или комета при переходе на соседний монитор.
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
/*
- resistance: 500
  $name: Сопротивление (в пикселях)
  $description: Сколько пикселей нужно «продавить» за границу монитора для перехода (рекомендуется 300-800; 0 — отключить).
- hardLock: false
  $name: Жёсткий барьер (переход только с клавишей)
  $description: Полностью блокирует переход курсора между мониторами, пока не зажата клавиша свободного перехода.
- resetTimeout: 300
  $name: Таймаут сброса (мс)
  $description: Через сколько миллисекунд паузы у границы накопленное усилие сбрасывается.
- bypassKey: ctrl
  $name: Клавиша свободного перехода
  $description: Удерживайте эту клавишу, чтобы свободно переходить через границу без сопротивления.
  $options:
  - none: Отключена
  - ctrl: Ctrl
  - shift: Shift
  - alt: Alt
- bypassWhileMouseDown: false
  $name: Свободный переход при зажатой ЛКМ
  $description: Отключает сопротивление во время перетаскивания окон или объектов левой кнопкой мыши.
- onlyFromPrimary: false
  $name: Барьер только с основного монитора
  $description: Сопротивление работает только при уходе с главного экрана, возврат обратно — мгновенный.
- enableAnimations: true
  $name: Анимации границы и перехода
  $description: Показывать свечение сопротивления у края экрана и анимацию при переходе на другой монитор.
- animationStyle: wave
  $name: Стиль анимации перехода
  $description: Визуальный эффект в точке перехода курсора между мониторами.
  $options:
  - wave: Волна (импульс)
  - portal: Портал (световая щель)
  - slide: Световой след (комета)
- animationDuration: 320
  $name: Длительность анимации перехода (мс)
  $description: Продолжительность эффекта прорыва границы в миллисекундах (150-800).
- animationColor: "#38BDF8"
  $name: Цвет анимации (HEX)
  $description: "Цвет свечения в формате #RRGGBB (например #38BDF8, #A855F7, #22C55E, #FFFFFF)."
- animationOpacity: 85
  $name: Яркость анимации (%)
  $description: Общая прозрачность эффекта от 10 до 100.
*/
// ==/WindhawkModSettings==

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cwchar>

#ifndef LLMHF_INJECTED
#define LLMHF_INJECTED 0x00000001
#endif
#ifndef LLMHF_LOWER_IL_INJECTED
#define LLMHF_LOWER_IL_INJECTED 0x00000002
#endif

static constexpr int CANVAS_SIZE = 200;
static constexpr float HALF_CANVAS = 100.0f;
static constexpr float PI_F = 3.14159265f;
static constexpr UINT WM_APP_WAKE_ANIM = WM_APP + 1;
static constexpr UINT_PTR ANIM_TIMER_ID = 1;
static constexpr wchar_t OVERLAY_CLASS_NAME[] = L"WindhawkStickyBordersOverlay_v2";

enum EdgeSide : int {
    EDGE_NONE = 0,
    EDGE_LEFT = 1,
    EDGE_RIGHT = 2,
    EDGE_TOP = 3,
    EDGE_BOTTOM = 4
};

enum AnimStyle : int {
    STYLE_WAVE = 0,
    STYLE_PORTAL = 1,
    STYLE_SLIDE = 2
};

// Настройки
static std::atomic<int> g_resistancePx{500};
static std::atomic<bool> g_hardLock{false};
static std::atomic<int> g_resetTimeoutMs{300};
static std::atomic<int> g_bypassVk{VK_CONTROL};
static std::atomic<bool> g_bypassWhileMouseDown{false};
static std::atomic<bool> g_onlyFromPrimary{false};
static std::atomic<bool> g_enableAnimations{true};
static std::atomic<int> g_animStyle{STYLE_WAVE};
static std::atomic<int> g_animDurationMs{320};
static std::atomic<uint32_t> g_animColorRGB{0x38BDF8};
static std::atomic<int> g_animOpacityPct{85};

// Служебные дескрипторы
static HANDLE g_instanceMutex = nullptr;
static HANDLE g_hookThread = nullptr;
static DWORD g_hookThreadId = 0;
static HANDLE g_hookReadyEvent = nullptr;
static BOOL g_hookInstalled = FALSE;
static HHOOK g_mouseHook = nullptr;

static HANDLE g_animThread = nullptr;
static DWORD g_animThreadId = 0;
static HANDLE g_animReadyEvent = nullptr;
static std::atomic<HWND> g_animHwnd{nullptr};

// Состояние текущего монитора (только поток хука)
static HMONITOR g_currentMonitor = nullptr;
static RECT g_currentRect = {0, 0, 0, 0};
static bool g_currentIsPrimary = false;
static ULONGLONG g_lastMonitorRefreshTime = 0;

static HMONITOR g_pendingTargetMonitor = nullptr;
static long long g_accumulatedPush = 0;
static ULONGLONG g_lastPushTime = 0;

// Общее состояние для оверлея анимации
struct AnimSharedState {
    bool pushActive = false;
    int pushX = 0;
    int pushY = 0;
    int pushEdge = EDGE_NONE;
    float pushProgress = 0.0f;
    bool pushHardLock = false;
    ULONGLONG lastPushTick = 0;

    bool burstActive = false;
    int burstX = 0;
    int burstY = 0;
    int burstEdge = EDGE_NONE;
    ULONGLONG burstStartTick = 0;
};

static SRWLOCK g_animLock = SRWLOCK_INIT;
static AnimSharedState g_animState;

static inline float ClampF(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static inline float SmoothStep(float edge0, float edge1, float x) {
    float t = ClampF((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static inline uint32_t PremultiplyBGRA(float r, float g, float b, float a) {
    a = ClampF(a, 0.0f, 1.0f);
    if (a < 0.002f) {
        return 0;
    }
    r = ClampF(r, 0.0f, 1.0f);
    g = ClampF(g, 0.0f, 1.0f);
    b = ClampF(b, 0.0f, 1.0f);

    uint32_t ua = static_cast<uint32_t>(a * 255.0f + 0.5f);
    uint32_t ur = static_cast<uint32_t>(r * ua + 0.5f);
    uint32_t ug = static_cast<uint32_t>(g * ua + 0.5f);
    uint32_t ub = static_cast<uint32_t>(b * ua + 0.5f);
    return (ua << 24) | (ur << 16) | (ug << 8) | ub;
}

static void EnablePerMonitorDpiV2() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        using SetThreadDpiAwarenessContextFn = void*(WINAPI*)(void*);
        auto pSetThreadDpiAwarenessContext =
            reinterpret_cast<SetThreadDpiAwarenessContextFn>(
                GetProcAddress(user32, "SetThreadDpiAwarenessContext"));
        if (pSetThreadDpiAwarenessContext) {
            pSetThreadDpiAwarenessContext(reinterpret_cast<void*>(static_cast<INT_PTR>(-4)));
        }
    }
}

static HMODULE GetSelfModule() {
    HMODULE hSelfMod = nullptr;
    GetModuleHandleExW(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&GetSelfModule),
        &hSelfMod);
    if (!hSelfMod) {
        hSelfMod = GetModuleHandleW(nullptr);
    }
    return hSelfMod;
}

static uint32_t ParseHexColor(PCWSTR str) {
    if (!str) {
        return 0x38BDF8;
    }
    while (*str == L' ' || *str == L'\t' || *str == L'#') {
        ++str;
    }
    if (wcslen(str) < 6) {
        return 0x38BDF8;
    }

    auto hexDigit = [](wchar_t c) -> int {
        if (c >= L'0' && c <= L'9') return c - L'0';
        if (c >= L'a' && c <= L'f') return 10 + (c - L'a');
        if (c >= L'A' && c <= L'F') return 10 + (c - L'A');
        return -1;
    };

    uint32_t result = 0;
    for (int i = 0; i < 6; ++i) {
        int d = hexDigit(str[i]);
        if (d < 0) {
            return 0x38BDF8;
        }
        result = (result << 4) | static_cast<uint32_t>(d);
    }
    return result;
}

static void LoadSettings() {
    int resistance = Wh_GetIntSetting(L"resistance");
    if (resistance < 0) resistance = 0;
    g_resistancePx.store(resistance, std::memory_order_relaxed);

    g_hardLock.store(Wh_GetIntSetting(L"hardLock") != 0, std::memory_order_relaxed);

    int timeout = Wh_GetIntSetting(L"resetTimeout");
    if (timeout < 0) timeout = 0;
    g_resetTimeoutMs.store(timeout, std::memory_order_relaxed);

    PCWSTR bypassKey = Wh_GetStringSetting(L"bypassKey");
    int vk = 0;
    if (bypassKey) {
        if (wcscmp(bypassKey, L"ctrl") == 0) vk = VK_CONTROL;
        else if (wcscmp(bypassKey, L"shift") == 0) vk = VK_SHIFT;
        else if (wcscmp(bypassKey, L"alt") == 0) vk = VK_MENU;
        Wh_FreeStringSetting(bypassKey);
    }
    g_bypassVk.store(vk, std::memory_order_relaxed);

    g_bypassWhileMouseDown.store(
        Wh_GetIntSetting(L"bypassWhileMouseDown") != 0,
        std::memory_order_relaxed);

    g_onlyFromPrimary.store(
        Wh_GetIntSetting(L"onlyFromPrimary") != 0,
        std::memory_order_relaxed);

    g_enableAnimations.store(
        Wh_GetIntSetting(L"enableAnimations") != 0,
        std::memory_order_relaxed);

    PCWSTR styleStr = Wh_GetStringSetting(L"animationStyle");
    int style = STYLE_WAVE;
    if (styleStr) {
        if (wcscmp(styleStr, L"portal") == 0) style = STYLE_PORTAL;
        else if (wcscmp(styleStr, L"slide") == 0) style = STYLE_SLIDE;
        Wh_FreeStringSetting(styleStr);
    }
    g_animStyle.store(style, std::memory_order_relaxed);

    int duration = Wh_GetIntSetting(L"animationDuration");
    if (duration < 100) duration = 100;
    if (duration > 1200) duration = 1200;
    g_animDurationMs.store(duration, std::memory_order_relaxed);

    PCWSTR colorStr = Wh_GetStringSetting(L"animationColor");
    g_animColorRGB.store(ParseHexColor(colorStr), std::memory_order_relaxed);
    if (colorStr) {
        Wh_FreeStringSetting(colorStr);
    }

    int opacity = Wh_GetIntSetting(L"animationOpacity");
    if (opacity < 10) opacity = 10;
    if (opacity > 100) opacity = 100;
    g_animOpacityPct.store(opacity, std::memory_order_relaxed);
}

static void WakeOverlay() {
    HWND hwnd = g_animHwnd.load(std::memory_order_acquire);
    if (hwnd) {
        PostMessageW(hwnd, WM_APP_WAKE_ANIM, 0, 0);
    }
}

static void NotifyAnimPush(int borderX, int borderY, int edge, float progress, bool hardLock, ULONGLONG now) {
    if (!g_enableAnimations.load(std::memory_order_relaxed)) {
        return;
    }
    AcquireSRWLockExclusive(&g_animLock);
    g_animState.pushActive = true;
    g_animState.pushX = borderX;
    g_animState.pushY = borderY;
    g_animState.pushEdge = edge;
    g_animState.pushProgress = progress;
    g_animState.pushHardLock = hardLock;
    g_animState.lastPushTick = now;
    ReleaseSRWLockExclusive(&g_animLock);
    WakeOverlay();
}

static void NotifyAnimClearPush() {
    AcquireSRWLockExclusive(&g_animLock);
    bool wasActive = g_animState.pushActive;
    g_animState.pushActive = false;
    ReleaseSRWLockExclusive(&g_animLock);
    if (wasActive) {
        WakeOverlay();
    }
}

static void NotifyAnimBurst(int borderX, int borderY, int edge, ULONGLONG now) {
    if (!g_enableAnimations.load(std::memory_order_relaxed)) {
        return;
    }
    AcquireSRWLockExclusive(&g_animLock);
    g_animState.pushActive = false;
    g_animState.burstActive = true;
    g_animState.burstX = borderX;
    g_animState.burstY = borderY;
    g_animState.burstEdge = edge;
    g_animState.burstStartTick = now;
    ReleaseSRWLockExclusive(&g_animLock);
    WakeOverlay();
}

// ============================================================================
// Поток оверлея и рендеринг анимаций (60 FPS)
// ============================================================================

struct OverlayRuntime {
    HDC memDC = nullptr;
    HBITMAP hBitmap = nullptr;
    HBITMAP hOldBitmap = nullptr;
    uint32_t* pixels = nullptr;
    bool timerRunning = false;
    bool isVisible = false;

    float smoothPushAlpha = 0.0f;
    float smoothProgress = 0.0f;
    int lastPushX = 0;
    int lastPushY = 0;
    int lastPushEdge = EDGE_NONE;
    bool lastPushHardLock = false;
};

static OverlayRuntime g_overlay;

static void RenderOverlayFrame(HWND hwnd) {
    if (!g_overlay.pixels || !g_overlay.memDC) {
        return;
    }

    if (!g_enableAnimations.load(std::memory_order_relaxed)) {
        if (g_overlay.isVisible) {
            ShowWindow(hwnd, SW_HIDE);
            g_overlay.isVisible = false;
        }
        if (g_overlay.timerRunning) {
            KillTimer(hwnd, ANIM_TIMER_ID);
            g_overlay.timerRunning = false;
        }
        g_overlay.smoothPushAlpha = 0.0f;
        return;
    }

    ULONGLONG now = GetTickCount64();
    int durationMs = g_animDurationMs.load(std::memory_order_relaxed);
    int resetTimeoutMs = g_resetTimeoutMs.load(std::memory_order_relaxed);
    if (resetTimeoutMs < 150) resetTimeoutMs = 150;

    AnimSharedState snap;
    AcquireSRWLockExclusive(&g_animLock);
    if (g_animState.pushActive && (now - g_animState.lastPushTick > static_cast<ULONGLONG>(resetTimeoutMs))) {
        g_animState.pushActive = false;
    }
    if (g_animState.burstActive && (now - g_animState.burstStartTick >= static_cast<ULONGLONG>(durationMs))) {
        g_animState.burstActive = false;
    }
    snap = g_animState;
    ReleaseSRWLockExclusive(&g_animLock);

    // Плавное появление и затухание индикатора сопротивления
    if (snap.pushActive) {
        g_overlay.lastPushX = snap.pushX;
        g_overlay.lastPushY = snap.pushY;
        g_overlay.lastPushEdge = snap.pushEdge;
        g_overlay.lastPushHardLock = snap.pushHardLock;
        g_overlay.smoothPushAlpha = ClampF(g_overlay.smoothPushAlpha + 0.24f, 0.0f, 1.0f);
        g_overlay.smoothProgress += (snap.pushProgress - g_overlay.smoothProgress) * 0.35f;
    } else {
        g_overlay.smoothPushAlpha = ClampF(g_overlay.smoothPushAlpha - 0.14f, 0.0f, 1.0f);
    }

    bool drawPush = (g_overlay.smoothPushAlpha > 0.01f) && (g_overlay.lastPushEdge != EDGE_NONE);
    bool drawBurst = snap.burstActive && (snap.burstEdge != EDGE_NONE);

    if (!drawPush && !drawBurst) {
        if (g_overlay.isVisible) {
            ShowWindow(hwnd, SW_HIDE);
            g_overlay.isVisible = false;
        }
        if (g_overlay.timerRunning) {
            KillTimer(hwnd, ANIM_TIMER_ID);
            g_overlay.timerRunning = false;
        }
        return;
    }

    int centerX = drawBurst ? snap.burstX : g_overlay.lastPushX;
    int centerY = drawBurst ? snap.burstY : g_overlay.lastPushY;
    int edge = drawBurst ? snap.burstEdge : g_overlay.lastPushEdge;

    float burstT = 0.0f;
    if (drawBurst) {
        burstT = ClampF(
            static_cast<float>(now - snap.burstStartTick) / static_cast<float>(durationMs),
            0.0f, 1.0f);
    }

    uint32_t rgb = g_animColorRGB.load(std::memory_order_relaxed);
    float baseR = static_cast<float>((rgb >> 16) & 0xFF) / 255.0f;
    float baseG = static_cast<float>((rgb >> 8) & 0xFF) / 255.0f;
    float baseB = static_cast<float>(rgb & 0xFF) / 255.0f;
    float opacityScale = static_cast<float>(g_animOpacityPct.load(std::memory_order_relaxed)) / 100.0f;
    int style = g_animStyle.load(std::memory_order_relaxed);

    float nowSec = static_cast<float>(now % 60000) * 0.001f;
    float pushLevel = g_overlay.lastPushHardLock
        ? (0.58f + 0.22f * std::sin(nowSec * 9.0f))
        : ClampF(g_overlay.smoothProgress, 0.08f, 1.0f);
    float pushHalfLen = 22.0f + 62.0f * pushLevel;

    float invT = 1.0f - burstT;
    float ease = 1.0f - invT * invT * invT;
    float fade = invT * invT;

    for (int py = 0; py < CANVAS_SIZE; ++py) {
        float dy = static_cast<float>(py) + 0.5f - HALF_CANVAS;
        uint32_t* row = g_overlay.pixels + py * CANVAS_SIZE;

        for (int px = 0; px < CANVAS_SIZE; ++px) {
            float dx = static_cast<float>(px) + 0.5f - HALF_CANVAS;

            // Перевод в локальные координаты стыка: u > 0 — в сторону нового монитора, v — вдоль стыка
            float u = 0.0f;
            float v = 0.0f;
            switch (edge) {
                case EDGE_RIGHT:  u = dx;  v = dy; break;
                case EDGE_LEFT:   u = -dx; v = dy; break;
                case EDGE_BOTTOM: u = dy;  v = dx; break;
                case EDGE_TOP:    u = -dy; v = dx; break;
                default: break;
            }

            float alpha = 0.0f;
            float whiteMix = 0.0f;

            // 1. Свечение сопротивления на краю текущего монитора
            if (drawPush && !drawBurst && u <= 12.0f && u >= -52.0f && std::fabs(v) <= pushHalfLen + 20.0f) {
                float distU = (u <= 0.0f) ? (-u) : (u * 3.8f);
                float absV = std::fabs(v);
                float vFade = 1.0f - SmoothStep(pushHalfLen * 0.50f, pushHalfLen + 14.0f, absV);
                float glow = std::exp(-distU / (7.0f + 14.0f * pushLevel)) * vFade * (0.42f + 0.58f * pushLevel);
                float core = std::exp(-(distU * distU) / 5.5f) *
                             (1.0f - SmoothStep(pushHalfLen * 0.68f, pushHalfLen + 3.0f, absV));
                alpha = ClampF((glow * 0.72f + core * 0.95f) * g_overlay.smoothPushAlpha, 0.0f, 1.0f);
                whiteMix = ClampF(core * 0.65f * g_overlay.smoothPushAlpha, 0.0f, 1.0f);
            }

            // 2. Анимация прорыва границы при переходе
            if (drawBurst) {
                float bAlpha = 0.0f;
                float bWhite = 0.0f;

                if (style == STYLE_WAVE) {
                    float cu = u - (10.0f * ease);
                    float dist = std::sqrt(cu * cu + v * v);
                    float ringR = 6.0f + 78.0f * ease;
                    float ringW = 11.0f * (1.0f - 0.55f * burstT);
                    float dr = std::fabs(dist - ringR);
                    float ring = std::exp(-(dr * dr) / (ringW * ringW * 0.45f)) * fade;
                    float dirBoost = 0.65f + 0.35f * SmoothStep(-18.0f, 16.0f, u);
                    float flash = (burstT < 0.45f)
                        ? std::exp(-(u * u * 0.07f + v * v * 0.004f)) * (1.0f - burstT / 0.45f)
                        : 0.0f;
                    bAlpha = ClampF(ring * dirBoost * 0.95f + flash * 0.90f, 0.0f, 1.0f);
                    bWhite = ClampF(flash * 0.80f + ring * 0.35f * fade, 0.0f, 1.0f);
                } else if (style == STYLE_PORTAL) {
                    float env = std::sin(burstT * PI_F);
                    float halfLen = 14.0f + 74.0f * env;
                    float width = 2.5f + 16.0f * env;
                    float normV = v / halfLen;
                    float lensW = (std::fabs(normV) < 1.0f)
                        ? width * std::sqrt(1.0f - normV * normV)
                        : 0.0f;
                    float slit = (lensW > 0.15f)
                        ? std::exp(-(u * u) / (lensW * lensW * 0.48f))
                        : 0.0f;
                    float halo = std::exp(-(u * u) / (width * width * 2.2f)) *
                                 (1.0f - SmoothStep(halfLen * 0.50f, halfLen + 14.0f, std::fabs(v)));
                    bAlpha = ClampF((slit * 0.95f + halo * 0.55f) * env, 0.0f, 1.0f);
                    bWhite = ClampF(slit * 0.72f * env, 0.0f, 1.0f);
                } else { // STYLE_SLIDE
                    float headU = -18.0f + 88.0f * ease;
                    float relU = u - headU;
                    float alongU = (relU > 0.0f)
                        ? std::exp(-(relU * relU) / 45.0f)
                        : std::exp(relU / 26.0f);
                    float spreadV = 12.0f + ((relU < 0.0f) ? (-relU * 0.22f) : 0.0f);
                    float acrossV = std::exp(-(v * v) / (spreadV * spreadV * 0.65f));
                    float comet = alongU * acrossV * fade;
                    float core = std::exp(-(relU * relU + v * v) / 65.0f) * fade;
                    bAlpha = ClampF(comet * 0.92f + core * 0.70f, 0.0f, 1.0f);
                    bWhite = ClampF(core * 0.80f, 0.0f, 1.0f);
                }

                alpha = ClampF(alpha + bAlpha, 0.0f, 1.0f);
                whiteMix = ClampF(whiteMix + bWhite, 0.0f, 1.0f);
            }

            alpha *= opacityScale;
            if (alpha < 0.004f) {
                row[px] = 0;
            } else {
                float w = whiteMix * 0.72f;
                float r = baseR + (1.0f - baseR) * w;
                float g = baseG + (1.0f - baseG) * w;
                float b = baseB + (1.0f - baseB) * w;
                row[px] = PremultiplyBGRA(r, g, b, alpha);
            }
        }
    }

    POINT ptDst = {centerX - CANVAS_SIZE / 2, centerY - CANVAS_SIZE / 2};
    SIZE sizeWnd = {CANVAS_SIZE, CANVAS_SIZE};
    POINT ptSrc = {0, 0};
    BLENDFUNCTION blend = {};
    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;

    if (!g_overlay.isVisible) {
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        g_overlay.isVisible = true;
    }

    UpdateLayeredWindow(hwnd, nullptr, &ptDst, &sizeWnd, g_overlay.memDC, &ptSrc, 0, &blend, ULW_ALPHA);
}

static LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_APP_WAKE_ANIM:
            if (!g_overlay.timerRunning) {
                SetTimer(hwnd, ANIM_TIMER_ID, 16, nullptr);
                g_overlay.timerRunning = true;
            }
            RenderOverlayFrame(hwnd);
            return 0;
        case WM_TIMER:
            if (wParam == ANIM_TIMER_ID) {
                RenderOverlayFrame(hwnd);
            }
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

static DWORD WINAPI AnimThreadProc(LPVOID) {
    EnablePerMonitorDpiV2();

    HMODULE hInst = GetSelfModule();
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = OverlayWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = OVERLAY_CLASS_NAME;

    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        Wh_Log(L"Sticky Monitor Borders: RegisterClassExW failed, error=%lu", GetLastError());
        if (g_animReadyEvent) SetEvent(g_animReadyEvent);
        return 1;
    }

    HWND hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        OVERLAY_CLASS_NAME,
        L"",
        WS_POPUP,
        0, 0, CANVAS_SIZE, CANVAS_SIZE,
        nullptr, nullptr, hInst, nullptr);

    if (!hwnd) {
        Wh_Log(L"Sticky Monitor Borders: CreateWindowExW failed, error=%lu", GetLastError());
        UnregisterClassW(OVERLAY_CLASS_NAME, hInst);
        if (g_animReadyEvent) SetEvent(g_animReadyEvent);
        return 1;
    }

    HDC screenDC = GetDC(nullptr);
    g_overlay.memDC = CreateCompatibleDC(screenDC);
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = CANVAS_SIZE;
    bmi.bmiHeader.biHeight = -CANVAS_SIZE;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    g_overlay.hBitmap = CreateDIBSection(screenDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (screenDC) {
        ReleaseDC(nullptr, screenDC);
    }

    if (g_overlay.memDC && g_overlay.hBitmap && bits) {
        g_overlay.hOldBitmap = static_cast<HBITMAP>(SelectObject(g_overlay.memDC, g_overlay.hBitmap));
        g_overlay.pixels = static_cast<uint32_t*>(bits);
    }

    g_animHwnd.store(hwnd, std::memory_order_release);
    if (g_animReadyEvent) {
        SetEvent(g_animReadyEvent);
    }

    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g_animHwnd.store(nullptr, std::memory_order_release);
    if (g_overlay.timerRunning) {
        KillTimer(hwnd, ANIM_TIMER_ID);
        g_overlay.timerRunning = false;
    }
    DestroyWindow(hwnd);
    UnregisterClassW(OVERLAY_CLASS_NAME, hInst);

    if (g_overlay.memDC) {
        if (g_overlay.hOldBitmap) {
            SelectObject(g_overlay.memDC, g_overlay.hOldBitmap);
            g_overlay.hOldBitmap = nullptr;
        }
        DeleteDC(g_overlay.memDC);
        g_overlay.memDC = nullptr;
    }
    if (g_overlay.hBitmap) {
        DeleteObject(g