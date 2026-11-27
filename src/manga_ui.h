#pragma once

#include "battery_tracker.h"
#include "imgui.h"
#include <d3d11.h>
#include <cstdint>

struct MangaPalette {
    ImU32 paper;
    ImU32 card;
    ImU32 cardAlt;
    ImU32 sidebar;
    ImU32 ink;
    ImU32 amber;
    ImU32 amberSoft;
    ImU32 halftone;
    ImU32 emerald;
    ImU32 danger;
    ImU32 muted;
    ImU32 gridLine;
    ImU32 sidebarText;
    ImU32 sidebarMuted;
    bool isDark;
};

struct MangaQuad {
    ImVec2 tl;
    ImVec2 tr;
    ImVec2 br;
    ImVec2 bl;
};

[[nodiscard]] MangaPalette GetMangaPalette(bool darkTheme) noexcept;
[[nodiscard]] ImU32 WithAlpha(ImU32 col, std::uint8_t alpha) noexcept;

// Creates a tiny 12x12 R8G8B8A8_UNORM halftone dot tile SRV for near-zero GPU cost screentone.
[[nodiscard]] ID3D11ShaderResourceView* CreateHalftoneSRV(ID3D11Device* device);

// Smooth exponential interpolation helper using io.DeltaTime.
[[nodiscard]] float ExpSmooth(float current, float target, float speed, float dt) noexcept;

// Draws a filled convex 4-point manga panel with crisp ink outline.
void DrawMangaPanel(
    ImDrawList* draw,
    const MangaQuad& quad,
    ImU32 fillCol,
    ImU32 inkCol,
    float borderThickness
);

// Draws a diagonal-fading halftone screentone in a rectangular/corner region.
void DrawHalftoneCorner(
    ImDrawList* draw,
    ImTextureID halftoneTex,
    ImVec2 regionMin,
    ImVec2 regionMax,
    int cornerIndex, // 0=TL, 1=TR, 2=BR, 3=BL
    ImU32 color,
    float tilePx
);

// Draws crisp radial manga speed-lines framing the edges of a panel rect.
void DrawMangaSpeedLines(
    ImDrawList* draw,
    ImVec2 minPt,
    ImVec2 maxPt,
    ImU32 inkCol,
    float dpiScale
);

// Draws a filled triangle arrowhead at `tip` pointing in `dirUnit`.
void DrawArrowhead(
    ImDrawList* draw,
    ImVec2 tip,
    ImVec2 dirUnit,
    float size,
    ImU32 col
);

// Draws a warm-amber comic speech bubble ("!" or "!!!") anchored near top-right.
void DrawComicSpeechBubble(
    ImDrawList* draw,
    ImVec2 anchor,
    const char* text,
    ImFont* font,
    ImU32 fillCol,
    ImU32 inkCol,
    float dpiScale
);

// Interactive hard-shadow manga binding card.
// Returns true when clicked. `hoverAnim` (0..1) and `pulseAnim` (0..1) are updated smoothly.
bool DrawMangaBindingCard(
    const char* id,
    ImVec2 pos,
    ImVec2 size,
    const char* inputBadge,
    const char* actionText,
    bool isActive,
    bool isCapturing,
    float& hoverAnim,
    float& pulseAnim,
    ImFont* cardFont,
    ImFont* badgeFont,
    const MangaPalette& pal,
    float dpiScale
);

// Smoothly animated ink-bordered pill toggle switch.
bool DrawMangaTogglePill(
    const char* id,
    ImVec2 pos,
    ImVec2 size,
    bool value,
    float& animState,
    ImU32 offBg,
    ImU32 onBg,
    ImU32 knobCol,
    ImU32 inkCol,
    float dpiScale
);

// Crisp ink-bordered button with optional hard offset shadow.
bool DrawMangaButton(
    const char* id,
    const char* label,
    ImVec2 size,
    ImU32 bgCol,
    ImU32 textCol,
    const MangaPalette& pal,
    float dpiScale,
    bool withShadow = true
);

// Custom ink-framed amber slider.
bool DrawMangaSliderFloat(
    const char* id,
    const char* label,
    float* v,
    float vMin,
    float vMax,
    const char* format,
    const MangaPalette& pal,
    float dpiScale
);

// Custom vector gamepad icon inside a warm-amber bordered box with tiny "!" badge.
void DrawControllerIconBox(
    ImDrawList* draw,
    ImVec2 topLeft,
    float size,
    bool connected,
    ImFont* badgeFont,
    const MangaPalette& pal,
    float dpiScale
);

// Crisp geometric arcade joystick icon (matching reference Stick Calibration panel).
void DrawArcadeJoystickIcon(
    ImDrawList* draw,
    ImVec2 center,
    float size,
    const MangaPalette& pal,
    float dpiScale
);

// Hard-shadow manga Quick Profile card for the 2x2 Overview grid.
// Returns true when clicked.
bool DrawMangaProfileCard(
    const char* id,
    ImVec2 pos,
    ImVec2 size,
    const char* title,
    const char* sublabel,
    bool isActive,
    float& hoverAnim,
    ImFont* titleFont,
    ImFont* subFont,
    const MangaPalette& pal,
    float dpiScale
);

// Compact controller battery icon + percentage, WIRED pill, or N/A badge with hover tooltip.
// Returns true when clicked to request an immediate battery refresh.
bool DrawMangaBatteryBadge(
    ImDrawList* draw,
    ImVec2 pos,
    const BatteryStatus& status,
    ImFont* font,
    const MangaPalette& pal,
    float dpiScale
);

// Hover-revealed 'i' info badge with smooth fade/pop animation and Manga Speech-Bubble Tooltip.
// Always reserves an 18x18*dpiScale slot at `slotPos` without shifting layout.
void DrawMangaInfoBadge(
    ImVec2 slotPos,
    float slotSize,
    bool rowHovered,
    float& revealAnim,
    const char* title,
    const char* body,
    ImFont* titleFont,
    ImFont* bodyFont,
    const MangaPalette& pal,
    float dpiScale
);

// Labeled calibration slider with reserved 'i' info badge slot and full-row anti-flicker detection.
bool DrawMangaCalibrationSlider(
    const char* id,
    const char* label,
    float* v,
    float vMin,
    float vMax,
    const char* format,
    const char* infoTitle,
    const char* infoBody,
    float& infoAnim,
    float labelColW,
    ImFont* labelFont,
    ImFont* tooltipTitleFont,
    const MangaPalette& pal,
    float dpiScale
);

// Safe 2-click confirm reset button (3.0s confirm window) with manga styling.
bool DrawMangaResetConfirmButton(
    const char* id,
    const char* defaultLabel,
    const char* confirmLabel,
    ImVec2 size,
    float& confirmTimer,
    const MangaPalette& pal,
    float dpiScale
);

// Brief amber status pill (e.g. "RESET COMPLETE").
void DrawMangaStatusPill(
    ImDrawList* draw,
    ImVec2 pos,
    const char* text,
    float alpha01,
    ImFont* font,
    const MangaPalette& pal,
    float dpiScale
);
