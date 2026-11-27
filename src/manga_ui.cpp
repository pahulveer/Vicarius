#include "manga_ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {
constexpr float kPi = 3.14159265358979323846f;

ImU32 LerpColor(ImU32 a, ImU32 b, float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    const auto ar = static_cast<float>((a >> IM_COL32_R_SHIFT) & 0xFF);
    const auto ag = static_cast<float>((a >> IM_COL32_G_SHIFT) & 0xFF);
    const auto ab = static_cast<float>((a >> IM_COL32_B_SHIFT) & 0xFF);
    const auto aa = static_cast<float>((a >> IM_COL32_A_SHIFT) & 0xFF);

    const auto br = static_cast<float>((b >> IM_COL32_R_SHIFT) & 0xFF);
    const auto bg = static_cast<float>((b >> IM_COL32_G_SHIFT) & 0xFF);
    const auto bb = static_cast<float>((b >> IM_COL32_B_SHIFT) & 0xFF);
    const auto ba = static_cast<float>((b >> IM_COL32_A_SHIFT) & 0xFF);

    const auto r = static_cast<int>(std::lround(ar + (br - ar) * t));
    const auto g = static_cast<int>(std::lround(ag + (bg - ag) * t));
    const auto bl = static_cast<int>(std::lround(ab + (bb - ab) * t));
    const auto al = static_cast<int>(std::lround(aa + (ba - aa) * t));
    return IM_COL32(r, g, bl, al);
}
}  // namespace

ImU32 WithAlpha(ImU32 col, std::uint8_t alpha) noexcept {
    return (col & 0x00FFFFFFu) | (static_cast<ImU32>(alpha) << 24);
}

MangaPalette GetMangaPalette(bool darkTheme) noexcept {
    if (!darkTheme) {
        return MangaPalette{
            /* paper       */ IM_COL32(246, 245, 240, 255),  // #F6F5F0
            /* card        */ IM_COL32(255, 255, 255, 255),  // #FFFFFF
            /* cardAlt     */ IM_COL32(240, 238, 230, 255),
            /* sidebar     */ IM_COL32(14, 17, 23, 255),     // #0E1117
            /* ink         */ IM_COL32(10, 12, 16, 255),     // #0A0C10
            /* amber       */ IM_COL32(255, 176, 0, 255),    // #FFB000
            /* amberSoft   */ IM_COL32(255, 224, 140, 255),
            /* halftone    */ IM_COL32(201, 197, 184, 255),  // #C9C5B8
            /* emerald     */ IM_COL32(0, 200, 83, 255),     // #00C853
            /* danger      */ IM_COL32(229, 57, 53, 255),
            /* muted       */ IM_COL32(105, 108, 114, 255),
            /* gridLine    */ IM_COL32(215, 212, 202, 255),
            /* sidebarText */ IM_COL32(246, 245, 240, 255),
            /* sidebarMuted*/ IM_COL32(140, 148, 162, 255),
            /* isDark      */ false
        };
    }
    return MangaPalette{
        /* paper       */ IM_COL32(18, 21, 28, 255),     // #12151C
        /* card        */ IM_COL32(26, 31, 41, 255),     // #1A1F29
        /* cardAlt     */ IM_COL32(34, 40, 52, 255),
        /* sidebar     */ IM_COL32(10, 12, 16, 255),     // #0A0C10
        /* ink         */ IM_COL32(238, 235, 226, 255),  // Crisp off-white ink
        /* amber       */ IM_COL32(255, 176, 0, 255),    // #FFB000
        /* amberSoft   */ IM_COL32(95, 68, 12, 255),
        /* halftone    */ IM_COL32(55, 63, 80, 255),
        /* emerald     */ IM_COL32(0, 230, 118, 255),    // #00E676
        /* danger      */ IM_COL32(255, 77, 77, 255),
        /* muted       */ IM_COL32(142, 150, 165, 255),
        /* gridLine    */ IM_COL32(42, 49, 62, 255),
        /* sidebarText */ IM_COL32(246, 245, 240, 255),
        /* sidebarMuted*/ IM_COL32(130, 138, 152, 255),
        /* isDark      */ true
    };
}

ID3D11ShaderResourceView* CreateHalftoneSRV(ID3D11Device* device) {
    if (device == nullptr) return nullptr;

    // Bake a 168x168 staggered 45-degree manga halftone dot tile so UVs 0..1
    // work natively with Dear ImGui's D3D11_TEXTURE_ADDRESS_CLAMP sampler.
    constexpr int kSize = 168;
    constexpr float kCell = 12.0f;
    constexpr float kDotRadius = 2.6f;
    std::vector<std::uint32_t> pixels(kSize * kSize, 0x00FFFFFFu);

    for (int y = 0; y < kSize; ++y) {
        const float fy = static_cast<float>(y);
        const int row = static_cast<int>(std::floor(fy / kCell));
        const float localY = (fy - static_cast<float>(row) * kCell) - (kCell * 0.5f);
        const float staggerX = (row % 2 != 0) ? (kCell * 0.5f) : 0.0f;

        for (int x = 0; x < kSize; ++x) {
            const float fx = static_cast<float>(x) + staggerX;
            const int col = static_cast<int>(std::floor(fx / kCell));
            const float localX = (fx - static_cast<float>(col) * kCell) - (kCell * 0.5f);
            const float dist = std::sqrt(localX * localX + localY * localY);
            const float cov = std::clamp(kDotRadius + 0.65f - dist, 0.0f, 1.0f);
            const auto alpha = static_cast<std::uint32_t>(std::lround(cov * 255.0f));
            pixels[static_cast<std::size_t>(y * kSize + x)] = (alpha << 24) | 0x00FFFFFFu;
        }
    }

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = kSize;
    desc.Height = kSize;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA initData{};
    initData.pSysMem = pixels.data();
    initData.SysMemPitch = kSize * 4;

    ID3D11Texture2D* tex = nullptr;
    if (FAILED(device->CreateTexture2D(&desc, &initData, &tex)) || tex == nullptr) {
        return nullptr;
    }

    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = desc.Format;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;

    ID3D11ShaderResourceView* srv = nullptr;
    device->CreateShaderResourceView(tex, &srvDesc, &srv);
    tex->Release();
    return srv;
}

float ExpSmooth(float current, float target, float speed, float dt) noexcept {
    if (dt <= 0.0f) return current;
    const float alpha = 1.0f - std::exp(-speed * std::min(dt, 0.1f));
    return current + (target - current) * alpha;
}

void DrawMangaPanel(
    ImDrawList* draw,
    const MangaQuad& quad,
    ImU32 fillCol,
    ImU32 inkCol,
    float borderThickness
) {
    const ImVec2 pts[4] = {quad.tl, quad.tr, quad.br, quad.bl};
    draw->AddConvexPolyFilled(pts, 4, fillCol);
    if (borderThickness > 0.0f) {
        draw->AddPolyline(pts, 4, inkCol, ImDrawFlags_Closed, borderThickness);
    }
}

void DrawHalftoneCorner(
    ImDrawList* draw,
    ImTextureID halftoneTex,
    ImVec2 regionMin,
    ImVec2 regionMax,
    int cornerIndex,
    ImU32 color,
    float tilePx
) {
    if (!halftoneTex || regionMax.x <= regionMin.x || regionMax.y <= regionMin.y) {
        return;
    }

    const ImU32 cSolid = WithAlpha(color, 210);
    const ImU32 cMid   = WithAlpha(color, 65);
    const ImU32 cZero  = WithAlpha(color, 0);

    ImU32 cTL = cZero, cTR = cZero, cBR = cZero, cBL = cZero;
    switch (cornerIndex) {
        case 0: cTL = cSolid; cTR = cMid;  cBL = cMid;  break;  // TL
        case 1: cTR = cSolid; cTL = cMid;  cBR = cMid;  break;  // TR
        case 2: cBR = cSolid; cTR = cMid;  cBL = cMid;  break;  // BR
        case 3: cBL = cSolid; cTL = cMid;  cBR = cMid;  break;  // BL
        default: break;
    }

    (void)tilePx;
    draw->PushTextureID(halftoneTex);
    draw->PrimReserve(6, 4);
    const ImDrawIdx baseIdx = static_cast<ImDrawIdx>(draw->_VtxCurrentIdx);
    draw->PrimWriteIdx(baseIdx + 0);
    draw->PrimWriteIdx(baseIdx + 1);
    draw->PrimWriteIdx(baseIdx + 2);
    draw->PrimWriteIdx(baseIdx + 0);
    draw->PrimWriteIdx(baseIdx + 2);
    draw->PrimWriteIdx(baseIdx + 3);

    draw->PrimWriteVtx(ImVec2(regionMin.x, regionMin.y), ImVec2(0.0f, 0.0f), cTL);
    draw->PrimWriteVtx(ImVec2(regionMax.x, regionMin.y), ImVec2(1.0f, 0.0f), cTR);
    draw->PrimWriteVtx(ImVec2(regionMax.x, regionMax.y), ImVec2(1.0f, 1.0f), cBR);
    draw->PrimWriteVtx(ImVec2(regionMin.x, regionMax.y), ImVec2(0.0f, 1.0f), cBL);
    draw->PopTextureID();
}

void DrawMangaSpeedLines(
    ImDrawList* draw,
    ImVec2 minPt,
    ImVec2 maxPt,
    ImU32 inkCol,
    float dpiScale
) {
    const float w = maxPt.x - minPt.x;
    const float h = maxPt.y - minPt.y;
    if (w <= 10.0f || h <= 10.0f) return;

    const ImVec2 center(minPt.x + w * 0.50f, minPt.y + h * 0.52f);
    const float maxR = std::sqrt(w * w + h * h) * 0.55f;

    draw->PushClipRect(minPt, maxPt, true);

    // Draw crisp radiating speed-lines around the outer perimeter (leaving center graph clean)
    constexpr int kRays = 56;
    for (int i = 0; i < kRays; ++i) {
        const float angle = (static_cast<float>(i) / static_cast<float>(kRays)) * 2.0f * kPi;
        const float cosA = std::cos(angle);
        const float sinA = std::sin(angle);

        // Vary inner start radius deterministically for authentic comic energy
        const float jitter = ((i * 37) % 11) / 11.0f;
        const float innerFrac = 0.68f + jitter * 0.16f;
        const float r0 = maxR * innerFrac;
        const float r1 = maxR * 1.15f;

        const ImVec2 p0(center.x + cosA * r0, center.y + sinA * r0);
        const ImVec2 p1(center.x + cosA * r1, center.y + sinA * r1);

        // Draw tapered wedge or crisp line
        const float perpX = -sinA * (0.9f + (i % 3) * 0.45f) * dpiScale;
        const float perpY =  cosA * (0.9f + (i % 3) * 0.45f) * dpiScale;
        const ImVec2 tri[3] = {
            p0,
            ImVec2(p1.x + perpX, p1.y + perpY),
            ImVec2(p1.x - perpX, p1.y - perpY)
        };
        draw->AddTriangleFilled(tri[0], tri[1], tri[2], WithAlpha(inkCol, 200));
    }

    draw->PopClipRect();
}

void DrawArrowhead(
    ImDrawList* draw,
    ImVec2 tip,
    ImVec2 dirUnit,
    float size,
    ImU32 col
) {
    const ImVec2 perp(-dirUnit.y, dirUnit.x);
    const ImVec2 base(tip.x - dirUnit.x * size, tip.y - dirUnit.y * size);
    const ImVec2 p1(base.x + perp.x * (size * 0.48f), base.y + perp.y * (size * 0.48f));
    const ImVec2 p2(base.x - perp.x * (size * 0.48f), base.y - perp.y * (size * 0.48f));
    draw->AddTriangleFilled(tip, p1, p2, col);
}

void DrawComicSpeechBubble(
    ImDrawList* draw,
    ImVec2 anchor,
    const char* text,
    ImFont* font,
    ImU32 fillCol,
    ImU32 inkCol,
    float dpiScale
) {
    const float fontSize = font ? font->FontSize : (14.0f * dpiScale);
    const ImVec2 textSize = font ? font->CalcTextSizeA(fontSize, 200.0f, 0.0f, text) : ImGui::CalcTextSize(text);
    const float rx = std::max(12.0f * dpiScale, textSize.x * 0.65f + 6.0f * dpiScale);
    const float ry = std::max(9.0f * dpiScale, textSize.y * 0.58f + 3.0f * dpiScale);
    const ImVec2 center(anchor.x, anchor.y - ry * 0.35f);

    // Bubble tail pointing down-left
    const ImVec2 tailPts[3] = {
        ImVec2(center.x - rx * 0.38f, center.y + ry * 0.62f),
        ImVec2(center.x - rx * 0.72f, center.y + ry * 1.45f),
        ImVec2(center.x - rx * 0.02f, center.y + ry * 0.88f)
    };

    draw->AddEllipseFilled(center, ImVec2(rx, ry), fillCol, 0.0f, 20);
    draw->AddTriangleFilled(tailPts[0], tailPts[1], tailPts[2], fillCol);

    draw->AddEllipse(center, ImVec2(rx, ry), inkCol, 0.0f, 20, 2.0f * dpiScale);
    // Cover inner tail seam with fill then stroke outer tail edges
    draw->AddTriangleFilled(
        ImVec2(center.x - rx * 0.36f, center.y + ry * 0.50f),
        ImVec2(center.x - rx * 0.62f, center.y + ry * 1.25f),
        ImVec2(center.x - rx * 0.05f, center.y + ry * 0.78f),
        fillCol
    );
    draw->AddLine(tailPts[0], tailPts[1], inkCol, 2.0f * dpiScale);
    draw->AddLine(tailPts[1], tailPts[2], inkCol, 2.0f * dpiScale);

    const ImVec2 textPos(center.x - textSize.x * 0.5f, center.y - textSize.y * 0.5f - 0.5f * dpiScale);
    draw->AddText(font, fontSize, textPos, inkCol, text);
}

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
) {
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetCursorScreenPos(pos);
    ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked();

    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    hoverAnim = ExpSmooth(hoverAnim, (hovered || isCapturing) ? 1.0f : 0.0f, 16.0f, io.DeltaTime);
    if (isActive || isCapturing) {
        pulseAnim = 1.0f;
    } else {
        pulseAnim = ExpSmooth(pulseAnim, 0.0f, 8.0f, io.DeltaTime);
    }

    const float lift = 2.0f * dpiScale * hoverAnim;
    const ImVec2 cardMin(pos.x - lift, pos.y - lift);
    const ImVec2 cardMax(cardMin.x + size.x, cardMin.y + size.y);

    const float shadowOff = (5.0f + 2.0f * hoverAnim) * dpiScale;
    const ImVec2 shadMin(pos.x + shadowOff, pos.y + shadowOff);
    const ImVec2 shadMax(pos.x + size.x + shadowOff, pos.y + size.y + shadowOff);

    ImDrawList* draw = ImGui::GetWindowDrawList();

    // Hard ink drop shadow with crisp diagonal hatching
    draw->AddRectFilled(shadMin, shadMax, pal.ink, 0.0f);
    draw->PushClipRect(shadMin, shadMax, true);
    const float hatchStep = 5.0f * dpiScale;
    for (float hx = -size.y; hx < size.x + size.y; hx += hatchStep) {
        draw->AddLine(
            ImVec2(shadMin.x + hx, shadMax.y),
            ImVec2(shadMin.x + hx + size.y * 0.5f, shadMin.y),
            pal.isDark ? IM_COL32(255, 176, 0, 75) : IM_COL32(246, 245, 240, 90),
            1.2f * dpiScale
        );
    }
    draw->PopClipRect();

    // Card background (flashes warm amber when physical button pressed or capturing)
    const ImU32 cardBg = isCapturing
        ? pal.amberSoft
        : LerpColor(pal.card, pal.amberSoft, pulseAnim * 0.65f);

    draw->AddRectFilled(cardMin, cardMax, cardBg, 0.0f);
    draw->AddRect(cardMin, cardMax, pal.ink, 0.0f, 0, 2.5f * dpiScale);

    // Left input keycap / button badge
    const float padX = 11.0f * dpiScale;
    const float badgeH = std::min(size.y - 16.0f * dpiScale, 32.0f * dpiScale);
    const ImVec2 bTextSize = badgeFont
        ? badgeFont->CalcTextSizeA(badgeFont->FontSize, 120.0f, 0.0f, inputBadge)
        : ImGui::CalcTextSize(inputBadge);
    const float badgeW = std::max(38.0f * dpiScale, bTextSize.x + 16.0f * dpiScale);
    const ImVec2 bMin(cardMin.x + padX, cardMin.y + (size.y - badgeH) * 0.5f);
    const ImVec2 bMax(bMin.x + badgeW, bMin.y + badgeH);

    // Keycap hard shadow + crisp rounded keycap
    draw->AddRectFilled(
        ImVec2(bMin.x + 2.0f * dpiScale, bMin.y + 2.0f * dpiScale),
        ImVec2(bMax.x + 2.0f * dpiScale, bMax.y + 2.0f * dpiScale),
        pal.ink,
        3.0f * dpiScale
    );
    draw->AddRectFilled(bMin, bMax, isActive ? pal.amber : pal.paper, 3.0f * dpiScale);
    draw->AddRect(bMin, bMax, pal.ink, 3.0f * dpiScale, 0, 2.0f * dpiScale);

    const float bFontSize = badgeFont ? badgeFont->FontSize : 14.0f * dpiScale;
    draw->AddText(
        badgeFont,
        bFontSize,
        ImVec2(bMin.x + (badgeW - bTextSize.x) * 0.5f, bMin.y + (badgeH - bTextSize.y) * 0.5f),
        pal.ink,
        inputBadge
    );

    // Crisp manga arrow (->)
    const float arrowX0 = bMax.x + 8.0f * dpiScale;
    const float arrowX1 = arrowX0 + 14.0f * dpiScale;
    const float arrowY = cardMin.y + size.y * 0.5f;
    draw->AddLine(ImVec2(arrowX0, arrowY), ImVec2(arrowX1 - 3.0f * dpiScale, arrowY), pal.ink, 2.6f * dpiScale);
    DrawArrowhead(draw, ImVec2(arrowX1, arrowY), ImVec2(1.0f, 0.0f), 7.5f * dpiScale, pal.ink);

    // Right action label (clipped cleanly inside card)
    const float textX = arrowX1 + 8.0f * dpiScale;
    const float cFontSize = cardFont ? cardFont->FontSize : 20.0f * dpiScale;
    const char* displayAction = isCapturing ? "PRESS KEY..." : actionText;
    const ImVec2 aTextSize = cardFont
        ? cardFont->CalcTextSizeA(cFontSize, 400.0f, 0.0f, displayAction)
        : ImGui::CalcTextSize(displayAction);

    draw->PushClipRect(ImVec2(textX, cardMin.y + 2.0f), ImVec2(cardMax.x - 6.0f * dpiScale, cardMax.y - 2.0f), true);
    draw->AddText(
        cardFont,
        cFontSize,
        ImVec2(textX, cardMin.y + (size.y - aTextSize.y) * 0.5f),
        pal.ink,
        displayAction
    );
    draw->PopClipRect();

    // Comic speech bubble perched on top-right corner when hovered, active, or capturing
    if (hovered || isActive || isCapturing || pulseAnim > 0.15f) {
        const char* exclaim = (isActive || isCapturing) ? "!!!" : "!";
        DrawComicSpeechBubble(
            draw,
            ImVec2(cardMax.x - 8.0f * dpiScale, cardMin.y + 2.0f * dpiScale),
            exclaim,
            badgeFont,
            pal.amber,
            pal.ink,
            dpiScale
        );
    }

    return clicked;
}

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
) {
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetCursorScreenPos(pos);
    ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked();

    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    animState = ExpSmooth(animState, value ? 1.0f : 0.0f, 15.0f, io.DeltaTime);

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float r = size.y * 0.5f;
    const ImVec2 pMax(pos.x + size.x, pos.y + size.y);
    const ImU32 trackCol = LerpColor(offBg, onBg, animState);

    draw->AddRectFilled(pos, pMax, trackCol, r);
    draw->AddRect(pos, pMax, inkCol, r, 0, 2.2f * dpiScale);

    const float pad = 3.5f * dpiScale;
    const float knobR = r - pad;
    const float knobX = (pos.x + r) + (size.x - 2.0f * r) * animState;
    const ImVec2 knobCenter(knobX, pos.y + r);

    draw->AddCircleFilled(knobCenter, knobR, knobCol, 24);
    draw->AddCircle(knobCenter, knobR, inkCol, 24, 1.8f * dpiScale);

    return clicked;
}

bool DrawMangaButton(
    const char* id,
    const char* label,
    ImVec2 size,
    ImU32 bgCol,
    ImU32 textCol,
    const MangaPalette& pal,
    float dpiScale,
    bool withShadow
) {
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    const bool clicked = ImGui::IsItemClicked();

    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    const float offset = active ? 1.5f * dpiScale : (hovered ? -1.0f * dpiScale : 0.0f);
    const ImVec2 bMin(pos.x + offset, pos.y + offset);
    const ImVec2 bMax(bMin.x + size.x, bMin.y + size.y);

    ImDrawList* draw = ImGui::GetWindowDrawList();
    if (withShadow) {
        const float sh = 3.0f * dpiScale;
        draw->AddRectFilled(ImVec2(pos.x + sh, pos.y + sh), ImVec2(pos.x + size.x + sh, pos.y + size.y + sh), pal.ink);
    }

    const ImU32 fill = hovered ? LerpColor(bgCol, pal.amber, 0.22f) : bgCol;
    draw->AddRectFilled(bMin, bMax, fill);
    draw->AddRect(bMin, bMax, pal.ink, 0.0f, 0, 2.2f * dpiScale);

    const ImVec2 textSize = ImGui::CalcTextSize(label);
    draw->AddText(
        ImVec2(bMin.x + (size.x - textSize.x) * 0.5f, bMin.y + (size.y - textSize.y) * 0.5f),
        textCol,
        label
    );

    return clicked;
}

namespace {
ImGuiID gEditingSliderId = 0;
char gSliderEditBuf[64]{};
bool gSliderEditFocus = false;

bool HandleSliderInlineEdit(
    ImGuiID trackId,
    ImVec2 trackMin,
    ImVec2 trackMax,
    float* v,
    float vMin,
    float vMax
) {
    if (gEditingSliderId != trackId) {
        return false;
    }

    ImGui::SetCursorScreenPos(trackMin);
    ImGui::SetNextItemWidth(std::max(40.0f, trackMax.x - trackMin.x));
    if (gSliderEditFocus) {
        ImGui::SetKeyboardFocusHere();
        gSliderEditFocus = false;
    }

    bool changed = false;
    const bool submitted = ImGui::InputText(
        "##slider_edit",
        gSliderEditBuf,
        sizeof(gSliderEditBuf),
        ImGuiInputTextFlags_CharsDecimal |
            ImGuiInputTextFlags_EnterReturnsTrue |
            ImGuiInputTextFlags_AutoSelectAll
    );

    if (submitted || ImGui::IsItemDeactivatedAfterEdit()) {
        char* endPtr = nullptr;
        const float parsed = std::strtof(gSliderEditBuf, &endPtr);
        if (endPtr != gSliderEditBuf && std::isfinite(parsed)) {
            const float clamped = std::clamp(parsed, vMin, vMax);
            if (std::abs(clamped - *v) > 1e-5f) {
                *v = clamped;
                changed = true;
            }
        }
        gEditingSliderId = 0;
    } else if (ImGui::IsKeyPressed(ImGuiKey_Escape) ||
               (!ImGui::IsItemActive() && !ImGui::IsItemFocused() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))) {
        gEditingSliderId = 0;
    }

    return changed;
}
}  // namespace

bool DrawMangaSliderFloat(
    const char* id,
    const char* label,
    float* v,
    float vMin,
    float vMax,
    const char* format,
    const MangaPalette& pal,
    float dpiScale
) {
    ImGui::PushID(id);
    const float fullW = ImGui::GetContentRegionAvail().x;
    const float barH = 24.0f * dpiScale;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 pMax(pos.x + fullW, pos.y + barH);

    const ImGuiID trackId = ImGui::GetID("##track");
    bool changed = false;

    if (gEditingSliderId == trackId) {
        changed = HandleSliderInlineEdit(trackId, pos, pMax, v, vMin, vMax);
        ImGui::PopID();
        return changed;
    }

    ImGui::InvisibleButton("##track", ImVec2(fullW, barH));
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();

    if (hovered || active) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    const ImGuiIO& io = ImGui::GetIO();
    if (hovered && (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) ||
                    (io.KeyCtrl && ImGui::IsMouseClicked(ImGuiMouseButton_Left)))) {
        gEditingSliderId = trackId;
        std::snprintf(gSliderEditBuf, sizeof(gSliderEditBuf), "%.4g", *v);
        gSliderEditFocus = true;
    } else if (active && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const float t = std::clamp((io.MousePos.x - pos.x) / std::max(1.0f, pMax.x - pos.x), 0.0f, 1.0f);
        const float newVal = vMin + t * (vMax - vMin);
        if (std::abs(newVal - *v) > 1e-5f) {
            *v = newVal;
            changed = true;
        }
    }

    const float norm = std::clamp((*v - vMin) / std::max(1e-5f, vMax - vMin), 0.0f, 1.0f);
    ImDrawList* draw = ImGui::GetWindowDrawList();

    // Background track
    draw->AddRectFilled(pos, pMax, pal.paper);
    // Amber fill
    if (norm > 0.0f) {
        draw->AddRectFilled(pos, ImVec2(pos.x + fullW * norm, pMax.y), pal.amber);
    }
    // Crisp ink border
    draw->AddRect(pos, pMax, pal.ink, 0.0f, 0, 2.0f * dpiScale);

    // Thumb notch
    const float thumbX = std::clamp(pos.x + fullW * norm, pos.x + 3.0f * dpiScale, pMax.x - 3.0f * dpiScale);
    draw->AddRectFilled(
        ImVec2(thumbX - 3.0f * dpiScale, pos.y - 2.0f * dpiScale),
        ImVec2(thumbX + 3.0f * dpiScale, pMax.y + 2.0f * dpiScale),
        pal.ink
    );

    char valBuf[64];
    std::snprintf(valBuf, sizeof(valBuf), format, *v);
    char fullBuf[128];
    std::snprintf(fullBuf, sizeof(fullBuf), "%s: %s", label, valBuf);

    const ImVec2 ts = ImGui::CalcTextSize(fullBuf);
    draw->AddText(
        ImVec2(pos.x + 8.0f * dpiScale, pos.y + (barH - ts.y) * 0.5f),
        pal.ink,
        fullBuf
    );

    ImGui::PopID();
    return changed;
}

void DrawControllerIconBox(
    ImDrawList* draw,
    ImVec2 topLeft,
    float size,
    bool connected,
    ImFont* badgeFont,
    const MangaPalette& pal,
    float dpiScale
) {
    const float h = size * 0.72f;
    const ImVec2 bMin = topLeft;
    const ImVec2 bMax(topLeft.x + size, topLeft.y + h);

    // Amber bordered box
    draw->AddRectFilled(bMin, bMax, IM_COL32(18, 22, 30, 255), 3.0f * dpiScale);
    draw->AddRect(bMin, bMax, pal.amber, 3.0f * dpiScale, 0, 2.2f * dpiScale);

    // Inner gamepad silhouette in amber
    const ImVec2 c(bMin.x + size * 0.5f, bMin.y + h * 0.52f);
    const float gw = size * 0.68f;
    const float gh = h * 0.54f;
    const ImU32 gpCol = connected ? pal.amber : pal.sidebarMuted;

    // Body + grips
    draw->AddRectFilled(
        ImVec2(c.x - gw * 0.42f, c.y - gh * 0.40f),
        ImVec2(c.x + gw * 0.42f, c.y + gh * 0.28f),
        gpCol,
        5.0f * dpiScale
    );
    draw->AddCircleFilled(ImVec2(c.x - gw * 0.34f, c.y + gh * 0.25f), gh * 0.28f, gpCol, 16);
    draw->AddCircleFilled(ImVec2(c.x + gw * 0.34f, c.y + gh * 0.25f), gh * 0.28f, gpCol, 16);

    // D-pad & face buttons cutouts
    const ImU32 cutCol = IM_COL32(14, 17, 23, 255);
    const float dSz = gh * 0.14f;
    draw->AddRectFilled(ImVec2(c.x - gw * 0.26f - dSz, c.y - dSz * 0.45f), ImVec2(c.x - gw * 0.26f + dSz, c.y + dSz * 0.45f), cutCol);
    draw->AddRectFilled(ImVec2(c.x - gw * 0.26f - dSz * 0.45f, c.y - dSz), ImVec2(c.x - gw * 0.26f + dSz * 0.45f, c.y + dSz), cutCol);

    draw->AddCircleFilled(ImVec2(c.x + gw * 0.22f, c.y - dSz * 0.5f), dSz * 0.45f, cutCol, 10);
    draw->AddCircleFilled(ImVec2(c.x + gw * 0.32f, c.y + dSz * 0.15f), dSz * 0.45f, cutCol, 10);

    // Tiny "!" badge on top-right corner
    const float badgeR = 8.5f * dpiScale;
    const ImVec2 badgeCenter(bMax.x - 2.0f * dpiScale, bMin.y + 2.0f * dpiScale);
    draw->AddCircleFilled(badgeCenter, badgeR, pal.amber, 16);
    draw->AddCircle(badgeCenter, badgeR, pal.ink, 16, 1.8f * dpiScale);
    const char* mark = connected ? "!" : "?";
    const float fSize = badgeFont ? badgeFont->FontSize : 12.0f * dpiScale;
    const ImVec2 ts = badgeFont ? badgeFont->CalcTextSizeA(fSize, 50.0f, 0.0f, mark) : ImGui::CalcTextSize(mark);
    draw->AddText(
        badgeFont,
        fSize,
        ImVec2(badgeCenter.x - ts.x * 0.5f, badgeCenter.y - ts.y * 0.5f),
        pal.ink,
        mark
    );
}

void DrawArcadeJoystickIcon(
    ImDrawList* draw,
    ImVec2 center,
    float size,
    const MangaPalette& pal,
    float dpiScale
) {
    // Base trapezoid (matching reference image)
    const float topW = size * 0.62f;
    const float botW = size * 1.15f;
    const float baseH = size * 0.44f;
    const float baseTopY = center.y + size * 0.05f;
    const float baseBotY = baseTopY + baseH;

    const ImVec2 basePts[4] = {
        ImVec2(center.x - topW * 0.5f, baseTopY),
        ImVec2(center.x + topW * 0.5f, baseTopY),
        ImVec2(center.x + botW * 0.5f, baseBotY),
        ImVec2(center.x - botW * 0.5f, baseBotY)
    };
    draw->AddConvexPolyFilled(basePts, 4, pal.card);
    draw->AddPolyline(basePts, 4, pal.ink, ImDrawFlags_Closed, 2.2f * dpiScale);

    // Dust washer ellipse
    draw->AddEllipseFilled(ImVec2(center.x, baseTopY + baseH * 0.38f), ImVec2(size * 0.14f, size * 0.06f), pal.ink, 0.0f, 16);

    // Stick shaft
    const float shaftW = 4.2f * dpiScale;
    const float shaftTopY = center.y - size * 0.25f;
    draw->AddRectFilled(
        ImVec2(center.x - shaftW * 0.5f, shaftTopY),
        ImVec2(center.x + shaftW * 0.5f, baseTopY + baseH * 0.36f),
        pal.ink
    );

    // Ball top
    const float ballR = size * 0.16f;
    draw->AddCircleFilled(ImVec2(center.x, shaftTopY), ballR, pal.ink, 20);
    // Crisp manga specular highlight on ball top
    draw->AddCircleFilled(ImVec2(center.x - ballR * 0.32f, shaftTopY - ballR * 0.32f), ballR * 0.26f, pal.card, 12);
}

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
) {
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetCursorScreenPos(pos);
    ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked();

    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    hoverAnim = ExpSmooth(hoverAnim, hovered ? 1.0f : 0.0f, 16.0f, io.DeltaTime);

    const float lift = 2.0f * dpiScale * hoverAnim;
    const ImVec2 cardMin(pos.x - lift, pos.y - lift);
    const ImVec2 cardMax(cardMin.x + size.x, cardMin.y + size.y);

    const float shadowOff = (4.5f + 1.5f * hoverAnim) * dpiScale;
    const ImVec2 shadMin(pos.x + shadowOff, pos.y + shadowOff);
    const ImVec2 shadMax(pos.x + size.x + shadowOff, pos.y + size.y + shadowOff);

    ImDrawList* draw = ImGui::GetWindowDrawList();

    // Hard ink drop shadow with diagonal hatching
    draw->AddRectFilled(shadMin, shadMax, pal.ink, 0.0f);
    draw->PushClipRect(shadMin, shadMax, true);
    const float hatchStep = 5.0f * dpiScale;
    for (float hx = -size.y; hx < size.x + size.y; hx += hatchStep) {
        draw->AddLine(
            ImVec2(shadMin.x + hx, shadMax.y),
            ImVec2(shadMin.x + hx + size.y * 0.5f, shadMin.y),
            pal.isDark ? IM_COL32(255, 176, 0, 75) : IM_COL32(246, 245, 240, 90),
            1.2f * dpiScale
        );
    }
    draw->PopClipRect();

    // Card background: subtle amber tint when active, hover lift tint otherwise
    const ImU32 activeBg = LerpColor(pal.card, pal.amberSoft, 0.24f);
    const ImU32 idleBg = LerpColor(pal.card, pal.amberSoft, hoverAnim * 0.22f);
    const ImU32 cardBg = isActive ? activeBg : idleBg;
    const ImU32 borderCol = isActive ? pal.amber : pal.ink;
    const float borderThick = isActive ? (3.2f * dpiScale) : (2.5f * dpiScale);

    draw->AddRectFilled(cardMin, cardMax, cardBg, 0.0f);
    draw->AddRect(cardMin, cardMax, borderCol, 0.0f, 0, borderThick);

    // Centered bold title + sublabel
    const float tFontSize = titleFont ? titleFont->FontSize : 22.0f * dpiScale;
    const float sFontSize = subFont ? subFont->FontSize : 14.0f * dpiScale;
    const ImVec2 tSize = titleFont ? titleFont->CalcTextSizeA(tFontSize, size.x, 0.0f, title) : ImGui::CalcTextSize(title);
    const ImVec2 sSize = subFont ? subFont->CalcTextSizeA(sFontSize, size.x, 0.0f, sublabel) : ImGui::CalcTextSize(sublabel);

    const float gap = 2.0f * dpiScale;
    const float totalH = tSize.y + gap + sSize.y;
    const float startY = cardMin.y + (size.y - totalH) * 0.5f;

    draw->PushClipRect(ImVec2(cardMin.x + 4.0f * dpiScale, cardMin.y + 2.0f), ImVec2(cardMax.x - 4.0f * dpiScale, cardMax.y - 2.0f), true);
    draw->AddText(
        titleFont,
        tFontSize,
        ImVec2(cardMin.x + (size.x - tSize.x) * 0.5f, startY),
        pal.ink,
        title
    );
    draw->AddText(
        subFont,
        sFontSize,
        ImVec2(cardMin.x + (size.x - sSize.x) * 0.5f, startY + tSize.y + gap),
        isActive ? pal.ink : pal.muted,
        sublabel
    );
    draw->PopClipRect();

    // Amber comic speech bubble ("!") perched at top-right corner when active
    if (isActive) {
        DrawComicSpeechBubble(
            draw,
            ImVec2(cardMax.x - 6.0f * dpiScale, cardMin.y + 2.0f * dpiScale),
            "!",
            subFont,
            pal.amber,
            pal.ink,
            dpiScale
        );
    }

    return clicked;
}

bool DrawMangaBatteryBadge(
    ImDrawList* draw,
    ImVec2 pos,
    const BatteryStatus& status,
    ImFont* font,
    const MangaPalette& pal,
    float dpiScale
) {
    const float fSize = font ? font->FontSize : 14.0f * dpiScale;
    ImVec2 badgeMin = pos;
    ImVec2 badgeMax = pos;

    if (status.state == BatteryState::Wired) {
        const char* wiredTxt = "WIRED";
        const ImVec2 ts = font ? font->CalcTextSizeA(fSize, 100.0f, 0.0f, wiredTxt) : ImGui::CalcTextSize(wiredTxt);
        const float padX = 5.0f * dpiScale;
        const float padY = 1.5f * dpiScale;
        const float usbW = 10.0f * dpiScale;
        const float gap = 4.0f * dpiScale;
        const float totalW = padX * 2.0f + usbW + gap + ts.x;
        const float totalH = ts.y + padY * 2.0f;

        badgeMin = pos;
        badgeMax = ImVec2(pos.x + totalW, pos.y + totalH);
        draw->AddRectFilled(badgeMin, badgeMax, IM_COL32(28, 34, 44, 255), 3.0f * dpiScale);
        draw->AddRect(badgeMin, badgeMax, pal.amber, 3.0f * dpiScale, 0, 1.2f * dpiScale);

        // Tiny USB plug glyph
        const float ux = badgeMin.x + padX;
        const float uy = badgeMin.y + (totalH - 7.0f * dpiScale) * 0.5f;
        draw->AddRectFilled(
            ImVec2(ux, uy + 1.5f * dpiScale),
            ImVec2(ux + 3.0f * dpiScale, uy + 5.5f * dpiScale),
            pal.amber
        );
        draw->AddRectFilled(
            ImVec2(ux + 3.0f * dpiScale, uy),
            ImVec2(ux + 8.5f * dpiScale, uy + 7.0f * dpiScale),
            pal.sidebarText,
            1.0f * dpiScale
        );
        draw->AddLine(
            ImVec2(ux + 8.5f * dpiScale, uy + 3.5f * dpiScale),
            ImVec2(ux + usbW, uy + 3.5f * dpiScale),
            pal.sidebarMuted,
            1.4f * dpiScale
        );

        draw->AddText(font, fSize, ImVec2(ux + usbW + gap, badgeMin.y + padY), pal.sidebarText, wiredTxt);
    } else if (status.state == BatteryState::DongleOrWired) {
        const char* dongleTxt = "USB / 2.4G";
        const ImVec2 ts = font ? font->CalcTextSizeA(fSize, 120.0f, 0.0f, dongleTxt) : ImGui::CalcTextSize(dongleTxt);
        const float padX = 5.5f * dpiScale;
        const float padY = 1.5f * dpiScale;
        badgeMin = pos;
        badgeMax = ImVec2(pos.x + ts.x + padX * 2.0f, pos.y + ts.y + padY * 2.0f);
        draw->AddRectFilled(badgeMin, badgeMax, IM_COL32(28, 34, 44, 255), 3.0f * dpiScale);
        draw->AddRect(badgeMin, badgeMax, pal.amber, 3.0f * dpiScale, 0, 1.2f * dpiScale);
        draw->AddText(font, fSize, ImVec2(badgeMin.x + padX, badgeMin.y + padY), pal.sidebarText, dongleTxt);
    } else if (status.state == BatteryState::Unknown || status.state == BatteryState::Disconnected) {
        const char* naTxt = "N/A";
        const ImVec2 ts = font ? font->CalcTextSizeA(fSize, 80.0f, 0.0f, naTxt) : ImGui::CalcTextSize(naTxt);
        const float padX = 5.0f * dpiScale;
        const float padY = 1.5f * dpiScale;
        badgeMin = pos;
        badgeMax = ImVec2(pos.x + ts.x + padX * 2.0f, pos.y + ts.y + padY * 2.0f);
        draw->AddRectFilled(badgeMin, badgeMax, IM_COL32(24, 28, 36, 220), 3.0f * dpiScale);
        draw->AddRect(badgeMin, badgeMax, pal.sidebarMuted, 3.0f * dpiScale, 0, 1.1f * dpiScale);
        draw->AddText(font, fSize, ImVec2(badgeMin.x + padX, badgeMin.y + padY), pal.sidebarMuted, naTxt);
    } else {
        const bool isCharging = (status.state == BatteryState::Charging);
        const bool isCharged = (status.state == BatteryState::Charged);
        const bool hasValidPct = (status.percent >= 0 && status.percent <= 100);
        const int clampedPct = isCharged ? 100 : (hasValidPct ? status.percent : 0);

        const ImU32 emeraldCol = IM_COL32(0x00, 0xC8, 0x53, 255);
        const ImU32 amberCol = IM_COL32(0xFF, 0xB0, 0x00, 255);
        const ImU32 crimsonCol = IM_COL32(0xE5, 0x39, 0x35, 255);

        ImU32 statusCol = amberCol;
        if (!isCharging && !isCharged) {
            statusCol = (clampedPct > 30) ? emeraldCol : ((clampedPct >= 16) ? amberCol : crimsonCol);
        }

        // Crisp manga ink battery icon
        const float batW = 19.0f * dpiScale;
        const float batH = 10.5f * dpiScale;
        const float nubW = 2.5f * dpiScale;
        const float nubH = 5.0f * dpiScale;
        const float iconY = pos.y + 2.0f * dpiScale;

        const ImVec2 b0(pos.x, iconY);
        const ImVec2 b1(pos.x + batW, iconY + batH);
        draw->AddRectFilled(b0, b1, IM_COL32(16, 18, 24, 220), 1.5f * dpiScale);
        draw->AddRect(b0, b1, statusCol, 1.5f * dpiScale, 0, 1.4f * dpiScale);
        draw->AddRectFilled(
            ImVec2(b1.x, iconY + (batH - nubH) * 0.5f),
            ImVec2(b1.x + nubW, iconY + (batH + nubH) * 0.5f),
            statusCol
        );

        const float innerPad = 2.0f * dpiScale;
        const float maxFillW = std::max(0.0f, batW - innerPad * 2.0f);
        const float fillRatio = (isCharged || hasValidPct) ? (static_cast<float>(clampedPct) / 100.0f) : 0.5f;
        const float fillW = maxFillW * fillRatio;
        if (fillW > 0.5f) {
            draw->AddRectFilled(
                ImVec2(b0.x + innerPad, b0.y + innerPad),
                ImVec2(b0.x + innerPad + fillW, b1.y - innerPad),
                statusCol
            );
        }

        // Sharp lightning bolt glyph for Charging / Charged
        if (isCharging || isCharged) {
            const float cx = b0.x + batW * 0.5f;
            const float cy = b0.y + batH * 0.5f;
            const ImVec2 bolt1(cx + 1.5f * dpiScale, cy - 4.0f * dpiScale);
            const ImVec2 bolt2(cx - 2.0f * dpiScale, cy + 0.5f * dpiScale);
            const ImVec2 bolt3(cx + 0.5f * dpiScale, cy + 0.5f * dpiScale);
            const ImVec2 bolt4(cx - 1.5f * dpiScale, cy + 4.0f * dpiScale);
            const ImVec2 bolt5(cx + 2.2f * dpiScale, cy - 0.5f * dpiScale);
            const ImVec2 bolt6(cx - 0.3f * dpiScale, cy - 0.5f * dpiScale);
            const ImU32 boltCol = IM_COL32(14, 16, 20, 255);
            draw->AddQuadFilled(bolt1, bolt2, bolt3, bolt6, boltCol);
            draw->AddQuadFilled(bolt3, bolt4, bolt5, bolt6, boltCol);
        }

        char pctBuf[24];
        if (isCharged) {
            std::snprintf(pctBuf, sizeof(pctBuf), "FULL 100%%");
        } else if (isCharging) {
            if (hasValidPct) {
                std::snprintf(pctBuf, sizeof(pctBuf), "CHG %d%%", clampedPct);
            } else {
                std::snprintf(pctBuf, sizeof(pctBuf), "CHG");
            }
        } else if (hasValidPct) {
            std::snprintf(pctBuf, sizeof(pctBuf), status.isEstimated ? "~%d%%" : "%d%%", clampedPct);
        } else {
            std::snprintf(pctBuf, sizeof(pctBuf), "N/A");
        }

        const ImVec2 textPos(b1.x + nubW + 4.0f * dpiScale, pos.y);
        draw->AddText(font, fSize, textPos, statusCol, pctBuf);
        const ImVec2 ts = font ? font->CalcTextSizeA(fSize, 120.0f, 0.0f, pctBuf) : ImGui::CalcTextSize(pctBuf);
        badgeMin = pos;
        badgeMax = ImVec2(textPos.x + ts.x, std::max(b1.y, pos.y + ts.y));
    }

    const bool hovered = ImGui::IsMouseHoveringRect(badgeMin, badgeMax, true);
    bool refreshClicked = false;
    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            refreshClicked = true;
        }

        const char* sourceLabel = "None";
        if (status.source == "SDL") {
            sourceLabel = "SDL HID";
        } else if (status.source == "BT") {
            sourceLabel = "Windows Bluetooth";
        } else if (status.source == "XInput") {
            sourceLabel = "XInput";
        }

        const char* stateLabel = "Unavailable";
        switch (status.state) {
            case BatteryState::Wired:         stateLabel = "Wired (USB)"; break;
            case BatteryState::DongleOrWired: stateLabel = "USB / 2.4G Dongle"; break;
            case BatteryState::OnBattery:     stateLabel = status.isEstimated ? "On Battery (Estimated)" : "On Battery"; break;
            case BatteryState::Charging:      stateLabel = "Charging"; break;
            case BatteryState::Charged:       stateLabel = "Fully Charged"; break;
            case BatteryState::Unknown:       stateLabel = "Unknown"; break;
            case BatteryState::Disconnected:  stateLabel = "Disconnected"; break;
        }

        const char* devName = status.deviceName.empty() ? "Unknown Controller" : status.deviceName.c_str();
        const char* sdlStr = status.rawSdlState.empty() ? "N/A" : status.rawSdlState.c_str();
        const char* xiStr = status.rawXInputType.empty() ? "N/A" : status.rawXInputType.c_str();

        char tipBody[512];
        if (status.state == BatteryState::DongleOrWired) {
            std::snprintf(
                tipBody,
                sizeof(tipBody),
                "Device: %s [%04X:%04X]\nSDL: %s | XInput: %s\nSource: %s | State: %s\n2.4GHz XInput dongles do not report battery %% to Windows. Switch to Bluetooth mode if supported.\n[ REFRESH ] Click badge",
                devName,
                static_cast<unsigned int>(status.vendor),
                static_cast<unsigned int>(status.product),
                sdlStr,
                xiStr,
                sourceLabel,
                stateLabel
            );
        } else {
            std::snprintf(
                tipBody,
                sizeof(tipBody),
                "Device: %s [%04X:%04X]\nSDL: %s | XInput: %s\nSource: %s | State: %s\n[ REFRESH ] Click badge",
                devName,
                static_cast<unsigned int>(status.vendor),
                static_cast<unsigned int>(status.product),
                sdlStr,
                xiStr,
                sourceLabel,
                stateLabel
            );
        }

        ImDrawList* fg = ImGui::GetForegroundDrawList();
        const float padX = 10.0f * dpiScale;
        const float padY = 7.0f * dpiScale;
        const float wrapW = 300.0f * dpiScale;
        ImFont* tipFont = font ? font : ImGui::GetFont();
        const float tipSize = tipFont ? tipFont->FontSize : 13.0f * dpiScale;
        const ImVec2 bodySz = tipFont ? tipFont->CalcTextSizeA(tipSize, wrapW, wrapW, tipBody)
                                      : ImGui::CalcTextSize(tipBody);
        const float boxW = bodySz.x + padX * 2.0f;
        const float boxH = bodySz.y + padY * 2.0f;

        ImVec2 boxMin(badgeMin.x, badgeMax.y + 6.0f * dpiScale);
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        if (boxMin.x + boxW > disp.x - 8.0f * dpiScale) {
            boxMin.x = disp.x - boxW - 8.0f * dpiScale;
        }
        if (boxMin.y + boxH > disp.y - 8.0f * dpiScale) {
            boxMin.y = badgeMin.y - boxH - 6.0f * dpiScale;
        }
        const ImVec2 boxMax(boxMin.x + boxW, boxMin.y + boxH);

        fg->AddRectFilled(
            ImVec2(boxMin.x + 3.0f * dpiScale, boxMin.y + 3.0f * dpiScale),
            ImVec2(boxMax.x + 3.0f * dpiScale, boxMax.y + 3.0f * dpiScale),
            pal.ink
        );
        fg->AddRectFilled(boxMin, boxMax, pal.card);
        fg->AddRect(boxMin, boxMax, pal.ink, 0.0f, 0, 1.8f * dpiScale);
        fg->AddText(tipFont, tipSize, ImVec2(boxMin.x + padX, boxMin.y + padY), pal.ink, tipBody, nullptr, wrapW);
    }

    return refreshClicked;
}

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
) {
    const ImGuiIO& io = ImGui::GetIO();
    revealAnim = ExpSmooth(revealAnim, rowHovered ? 1.0f : 0.0f, 24.0f, io.DeltaTime);
    if (revealAnim < 0.01f && !rowHovered) {
        revealAnim = 0.0f;
        return;
    }

    const ImVec2 slotMin = slotPos;
    const ImVec2 slotMax(slotPos.x + slotSize, slotPos.y + slotSize);
    const bool badgeHovered = rowHovered && ImGui::IsMouseHoveringRect(slotMin, slotMax, true);
    if (badgeHovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    const auto alphaByte = static_cast<std::uint8_t>(std::lround(std::clamp(revealAnim, 0.0f, 1.0f) * 255.0f));
    const float scale = 0.78f + 0.22f * revealAnim;
    const float drawSize = slotSize * scale;
    const ImVec2 center(slotMin.x + slotSize * 0.5f, slotMin.y + slotSize * 0.5f);
    const ImVec2 bMin(center.x - drawSize * 0.5f, center.y - drawSize * 0.5f);
    const ImVec2 bMax(center.x + drawSize * 0.5f, center.y + drawSize * 0.5f);

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImU32 fillCol = badgeHovered ? WithAlpha(pal.amber, alphaByte) : WithAlpha(pal.card, alphaByte);
    const ImU32 borderCol = WithAlpha(pal.ink, alphaByte);
    const ImU32 glyphCol = (pal.isDark && badgeHovered)
        ? IM_COL32(10, 12, 16, alphaByte)
        : WithAlpha(pal.ink, alphaByte);

    draw->AddRectFilled(bMin, bMax, fillCol);
    draw->AddRect(bMin, bMax, borderCol, 0.0f, 0, 1.5f * dpiScale);

    ImFont* gFont = bodyFont ? bodyFont : ImGui::GetFont();
    const float gSize = gFont ? gFont->FontSize : (14.0f * dpiScale);
    const ImVec2 gTextSize = gFont ? gFont->CalcTextSizeA(gSize, 64.0f, 0.0f, "i") : ImGui::CalcTextSize("i");
    draw->AddText(
        gFont,
        gSize,
        ImVec2(center.x - gTextSize.x * 0.5f, center.y - gTextSize.y * 0.5f),
        glyphCol,
        "i"
    );

    if (!badgeHovered || title == nullptr || body == nullptr) {
        return;
    }

    // Manga Speech-Bubble Tooltip on ForegroundDrawList (never clips drop shadow)
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const float padX = 11.0f * dpiScale;
    const float padY = 9.0f * dpiScale;
    const float gapY = 4.0f * dpiScale;
    const float maxBoxW = 290.0f * dpiScale;
    const float wrapW = maxBoxW - padX * 2.0f;

    ImFont* tFont = titleFont ? titleFont : ImGui::GetFont();
    ImFont* bFont = bodyFont ? bodyFont : ImGui::GetFont();
    const float tSize = tFont ? tFont->FontSize : (15.0f * dpiScale);
    const float bSize = bFont ? bFont->FontSize : (14.0f * dpiScale);

    const ImVec2 titleSz = tFont ? tFont->CalcTextSizeA(tSize, wrapW, wrapW, title) : ImGui::CalcTextSize(title);
    const ImVec2 bodySz = bFont ? bFont->CalcTextSizeA(bSize, wrapW, wrapW, body) : ImGui::CalcTextSize(body);

    const float tipW = std::min(maxBoxW, std::max(titleSz.x, bodySz.x) + padX * 2.0f);
    const float tipH = padY * 2.0f + titleSz.y + gapY + bodySz.y;
    const float shadowOff = 4.0f * dpiScale;
    const float margin = 8.0f * dpiScale;

    float tipX = slotMax.x + 8.0f * dpiScale;
    float tipY = slotMin.y - 4.0f * dpiScale;

    if (tipX + tipW + shadowOff + margin > io.DisplaySize.x) {
        tipX = slotMin.x - tipW - 8.0f * dpiScale;
    }
    tipX = std::clamp(tipX, margin, std::max(margin, io.DisplaySize.x - tipW - shadowOff - margin));

    if (tipY + tipH + shadowOff + margin > io.DisplaySize.y) {
        tipY = io.DisplaySize.y - tipH - shadowOff - margin;
    }
    tipY = std::max(margin, tipY);

    const ImVec2 tipMin(tipX, tipY);
    const ImVec2 tipMax(tipX + tipW, tipY + tipH);

    const ImU32 bgCol = pal.isDark ? IM_COL32(21, 26, 36, 255) : IM_COL32(255, 255, 255, 255);
    const ImU32 shadowCol = pal.isDark ? IM_COL32(6, 8, 12, 255) : pal.ink;

    fg->AddRectFilled(
        ImVec2(tipMin.x + shadowOff, tipMin.y + shadowOff),
        ImVec2(tipMax.x + shadowOff, tipMax.y + shadowOff),
        shadowCol
    );
    fg->AddRectFilled(tipMin, tipMax, bgCol);
    fg->AddRect(tipMin, tipMax, pal.ink, 0.0f, 0, 2.0f * dpiScale);

    fg->AddText(tFont, tSize, ImVec2(tipMin.x + padX, tipMin.y + padY), pal.amber, title, nullptr, wrapW);
    fg->AddText(bFont, bSize, ImVec2(tipMin.x + padX, tipMin.y + padY + titleSz.y + gapY), pal.ink, body, nullptr, wrapW);
}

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
) {
    ImGui::PushID(id);
    const float startLocalX = ImGui::GetCursorPosX();
    const float fullW = ImGui::GetContentRegionAvail().x;
    const float rowH = 22.0f * dpiScale;
    const float badgeSize = 18.0f * dpiScale;
    const ImVec2 rowMin = ImGui::GetCursorScreenPos();
    const ImVec2 rowMax(rowMin.x + fullW, rowMin.y + rowH);

    const float clampedLabelW = std::min(labelColW, fullW * 0.56f);
    const float sliderX = rowMin.x + clampedLabelW;
    const float sliderW = std::max(40.0f * dpiScale, fullW - clampedLabelW);
    const ImVec2 sliderMin(sliderX, rowMin.y);
    const ImVec2 sliderMax(sliderX + sliderW, rowMin.y + rowH);

    const ImGuiID trackId = ImGui::GetID("##track");
    bool changed = false;
    bool sliderHovered = false;
    bool sliderActive = false;

    if (gEditingSliderId == trackId) {
        changed = HandleSliderInlineEdit(trackId, sliderMin, sliderMax, v, vMin, vMax);
    } else {
        ImGui::SetCursorScreenPos(sliderMin);
        ImGui::InvisibleButton("##track", ImVec2(sliderW, rowH));
        sliderHovered = ImGui::IsItemHovered();
        sliderActive = ImGui::IsItemActive();
        if (sliderHovered || sliderActive) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }

        const ImGuiIO& io = ImGui::GetIO();
        if (sliderHovered && (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) ||
                              (io.KeyCtrl && ImGui::IsMouseClicked(ImGuiMouseButton_Left)))) {
            gEditingSliderId = trackId;
            std::snprintf(gSliderEditBuf, sizeof(gSliderEditBuf), "%.4g", *v);
            gSliderEditFocus = true;
        } else if (sliderActive && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const float t = std::clamp((io.MousePos.x - sliderMin.x) / std::max(1.0f, sliderMax.x - sliderMin.x), 0.0f, 1.0f);
            const float newVal = vMin + t * (vMax - vMin);
            if (std::abs(newVal - *v) > 1e-5f) {
                *v = newVal;
                changed = true;
            }
        }
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImFont* lFont = labelFont ? labelFont : ImGui::GetFont();
    const float lFontSize = lFont ? lFont->FontSize : (14.0f * dpiScale);
    const ImVec2 lTextSz = lFont ? lFont->CalcTextSizeA(lFontSize, clampedLabelW, 0.0f, label) : ImGui::CalcTextSize(label);
    draw->AddText(
        lFont,
        lFontSize,
        ImVec2(rowMin.x, rowMin.y + (rowH - lTextSz.y) * 0.5f),
        pal.ink,
        label
    );

    if (gEditingSliderId != trackId) {
        // Draw slider track + amber fill + ink border + thumb notch + value readout
        const float norm = std::clamp((*v - vMin) / std::max(1e-5f, vMax - vMin), 0.0f, 1.0f);
        draw->AddRectFilled(sliderMin, sliderMax, pal.paper);
        if (norm > 0.0f) {
            draw->AddRectFilled(sliderMin, ImVec2(sliderMin.x + sliderW * norm, sliderMax.y), pal.amber);
        }
        draw->AddRect(sliderMin, sliderMax, pal.ink, 0.0f, 0, 2.0f * dpiScale);

        const float thumbX = std::clamp(sliderMin.x + sliderW * norm, sliderMin.x + 3.0f * dpiScale, sliderMax.x - 3.0f * dpiScale);
        draw->AddRectFilled(
            ImVec2(thumbX - 3.0f * dpiScale, sliderMin.y - 2.0f * dpiScale),
            ImVec2(thumbX + 3.0f * dpiScale, sliderMax.y + 2.0f * dpiScale),
            pal.ink
        );

        char valBuf[64];
        std::snprintf(valBuf, sizeof(valBuf), format, *v);
        const ImVec2 valSz = lFont ? lFont->CalcTextSizeA(lFontSize, sliderW, 0.0f, valBuf) : ImGui::CalcTextSize(valBuf);
        draw->AddText(
            lFont,
            lFontSize,
            ImVec2(sliderMax.x - valSz.x - 8.0f * dpiScale, sliderMin.y + (rowH - valSz.y) * 0.5f),
            pal.ink,
            valBuf
        );
    }

    // Anti-flicker full-row detection & reserved 18x18 'i' badge right next to the label.
    // Never reveal or interact with the badge while any slider is being dragged.
    const bool rowHovered = !sliderActive && !ImGui::IsAnyItemActive() && ImGui::IsMouseHoveringRect(rowMin, rowMax, true);
    const float badgeX = std::min(rowMin.x + lTextSz.x + 6.0f * dpiScale, sliderMin.x - badgeSize - 4.0f * dpiScale);
    const float badgeY = rowMin.y + (rowH - badgeSize) * 0.5f;
    DrawMangaInfoBadge(
        ImVec2(badgeX, badgeY),
        badgeSize,
        rowHovered,
        infoAnim,
        infoTitle,
        infoBody,
        tooltipTitleFont,
        lFont,
        pal,
        dpiScale
    );

    ImGui::SetCursorPosX(startLocalX);
    ImGui::PopID();
    return changed;
}

bool DrawMangaResetConfirmButton(
    const char* id,
    const char* defaultLabel,
    const char* confirmLabel,
    ImVec2 size,
    float& confirmTimer,
    const MangaPalette& pal,
    float dpiScale
) {
    const ImGuiIO& io = ImGui::GetIO();
    if (confirmTimer > 0.0f) {
        confirmTimer = std::max(0.0f, confirmTimer - io.DeltaTime);
    }

    const bool confirming = (confirmTimer > 0.0f);
    const ImU32 bgCol = confirming ? pal.danger : pal.card;
    const ImU32 txtCol = confirming ? IM_COL32(255, 255, 255, 255) : pal.ink;
    const char* label = confirming ? confirmLabel : defaultLabel;

    if (DrawMangaButton(id, label, size, bgCol, txtCol, pal, dpiScale, false)) {
        if (confirming) {
            confirmTimer = 0.0f;
            return true;
        }
        confirmTimer = 3.0f;
    }
    return false;
}

void DrawMangaStatusPill(
    ImDrawList* draw,
    ImVec2 pos,
    const char* text,
    float alpha01,
    ImFont* font,
    const MangaPalette& pal,
    float dpiScale
) {
    if (alpha01 <= 0.01f || text == nullptr) {
        return;
    }
    const auto a = static_cast<std::uint8_t>(std::lround(std::clamp(alpha01, 0.0f, 1.0f) * 255.0f));
    ImFont* f = font ? font : ImGui::GetFont();
    const float fSize = f ? f->FontSize : (13.0f * dpiScale);
    const ImVec2 ts = f ? f->CalcTextSizeA(fSize, 200.0f, 0.0f, text) : ImGui::CalcTextSize(text);

    const float padX = 8.0f * dpiScale;
    const float padY = 3.0f * dpiScale;
    const ImVec2 pMin(pos.x, pos.y);
    const ImVec2 pMax(pos.x + ts.x + padX * 2.0f, pos.y + ts.y + padY * 2.0f);

    draw->AddRectFilled(pMin, pMax, WithAlpha(pal.amber, a));
    draw->AddRect(pMin, pMax, WithAlpha(pal.ink, a), 0.0f, 0, 1.8f * dpiScale);
    const ImU32 txtCol = pal.isDark ? IM_COL32(10, 12, 16, a) : WithAlpha(pal.ink, a);
    draw->AddText(f, fSize, ImVec2(pMin.x + padX, pMin.y + padY), txtCol, text);
}
